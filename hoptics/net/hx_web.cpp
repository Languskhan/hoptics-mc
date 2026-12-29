// Hoptics-MC web page (see hx_web.h). MIT licence.
#include "hx_web.h"
#include "hx_log.h"
#include "hx_ota.h"
#include "hx_parse.h"
#include "hx_session.h"
#include "hx_tls.h"
#include "map/hx_tiles.h"

#if defined(ARDUINO_ARCH_ESP32)
#include "hx_sd.h"
#include "hx_web_files.h"
#include <Arduino.h>
#include <ff.h>
#include <Preferences.h>
#include <esp_http_server.h>
#include <esp_system.h>
#include <esp_heap_caps.h>
#include <freertos/FreeRTOS.h>
#include <freertos/semphr.h>
#include <lwip/sockets.h>
#include <algorithm>
#include <string.h>
#include "hx_feed.h"
#include "hx_reachpath.h"

namespace hxweb
{
namespace
{
httpd_handle_t srv = nullptr;
httpd_handle_t plain = nullptr; // HTTPS: port 80 only sends browsers on to https://
bool secure = false;
SemaphoreHandle_t lock = nullptr;  // the PIN, the sessions and the waiting query
SemaphoreHandle_t one = nullptr;   // one data request at a time
SemaphoreHandle_t ready = nullptr; // the main loop answered
char pin[8] = "";
constexpr uint32_t SESSION_MS = 12ul * 3600 * 1000;
struct Session {
    char tok[33];
    uint32_t last;
} ses[4] = {};
// Wrong PINs are counted per address (#7): five free tries, then a lock of a minute that doubles with each wrong PIN
// after it, up to 15 minutes, so one device on the Wi-Fi can't keep the owner out. Across all addresses, 50 wrong PINs
// within an hour lock sign-in for everyone for 15 minutes: someone who keeps changing address still gets no more than
// about 50 guesses an hour (a million PINs: well over a year). A new PIN on the node clears every lock
struct Strike {
    uint8_t ip[16]; // the address (IPv4 as ::ffff:a.b.c.d)
    uint16_t fails;
    uint32_t until; // locked until (0: not locked)
    uint32_t at;    // last wrong PIN
} strikes[8] = {};
uint16_t hourFails = 0;
uint32_t hourFrom = 0, allUntil = 0;

// the sessions survive a restart (a firmware update over Wi-Fi restarts the node: the page shouldn't have to sign
// in again): their tokens are kept with the PIN they were made under and the time each has left, and only come back
// for that PIN. millis() starts over at every boot, so the time left is what is kept, and a session that has run out
// is not kept at all. It is saved when a browser signs in or out and every SNAPSHOT_MS while any is signed in, so a
// restart finds a session at most that much too generous. The time the node is off is not counted: there is no clock
// that keeps time through a power cut, so a session comes back with what it had left when the node went down
constexpr uint32_t SNAPSHOT_MS = 10 * 60 * 1000;
volatile bool savedLive = false;      // the last save held a session that was still good (or one was just restored)
SemaphoreHandle_t nvLock = nullptr;   // one save at a time: an older snapshot can't land after a newer one
// every lock the server uses, made by whichever of start(), setPin() and setFeed() runs first. Each is made if it is
// missing, so none can be left out: setFeed() once made the first three only, and the first sign-in then took a
// nvLock that didn't exist (an assert in xQueueSemaphoreTake, a restart)
void makeLocks()
{
    if (!lock)
        lock = xSemaphoreCreateMutex();
    if (!one)
        one = xSemaphoreCreateMutex();
    if (!ready)
        ready = xSemaphoreCreateBinary();
    if (!nvLock)
        nvLock = xSemaphoreCreateMutex();
}
void keepSessions()
{
    if (!nvLock || !lock) // couldn't be made (out of memory at start): nothing is kept, the sign-in still works
        return;
    xSemaphoreTake(nvLock, portMAX_DELAY);
    char toks[4][33];
    uint32_t left[4];
    xSemaphoreTake(lock, portMAX_DELAY);
    const uint32_t now = millis();
    bool live = false;
    for (int i = 0; i < 4; i++) {
        left[i] = ses[i].tok[0] ? hxsession::remaining(now, ses[i].last, SESSION_MS) : 0;
        if (left[i])
            memcpy(toks[i], ses[i].tok, 33);
        else
            memset(toks[i], 0, 33);
        live = live || left[i];
    }
    char p[8];
    memcpy(p, pin, sizeof(p));
    xSemaphoreGive(lock);
    Preferences nv;
    if (nv.begin("hxweb", false)) {
        // a power cut between these two writes can pair a slot's old token with the new time left, but only in a slot
        // whose sign-in changed since the last save, and never for longer than SESSION_MS
        nv.putBytes("sesleft", left, sizeof(left));
        nv.putBytes("ses", toks, sizeof(toks));
        nv.putString("sespin", p);
        nv.end();
        savedLive = live;
    }
    xSemaphoreGive(nvLock);
}
volatile bool waiting = false; // read without the lock by the main loop on every pass
bool taken = false;
Query pending;
std::string *reply = nullptr;

// what the page may load and talk to: itself, the map tiles, the terrain service, the published Hoptics builds (its
// "Check for updates": raw.githubusercontent.com, read only; the node checks every image itself), and the live feed's
// server only (setFeed). Kept whole between changes: the server sends the header from this buffer (one server task; setFeed runs
// on the main loop, so it's written under the lock and copied out per request)
char csp[480] = "";
// img-src https: lets chat show pictures people link to (GIFs and the like) and the map tiles; scripts and
// connections stay limited to this node and the few sites named here; font-src data: is for the theme fonts built into the page
void makeCsp(const char *feedOrigin)
{
    snprintf(csp, sizeof(csp),
             "default-src 'self'; script-src 'self'; style-src 'self' 'unsafe-inline'; img-src 'self' data: "
             "https:; font-src 'self' data:; connect-src 'self'%s%s https://api.open-meteo.com https://raw.githubusercontent.com; frame-ancestors 'none'; "
             "base-uri 'none'; form-action 'none'",
             feedOrigin[0] ? " " : "", feedOrigin);
}

void headers(httpd_req_t *r)
{
    static char c[sizeof(csp)]; // the server's one task: its own copy, alive until the reply is sent
    xSemaphoreTake(lock, portMAX_DELAY);
    if (!csp[0])
        makeCsp("");
    memcpy(c, csp, sizeof(c));
    xSemaphoreGive(lock);
    httpd_resp_set_hdr(r, "X-Content-Type-Options", "nosniff");
    httpd_resp_set_hdr(r, "X-Frame-Options", "DENY");
    httpd_resp_set_hdr(r, "Referrer-Policy", "no-referrer");
    httpd_resp_set_hdr(r, "Content-Security-Policy", c);
}

// the Host header names this node on the local network (hxparse::localHost): not a website's own name pointed at the
// node's address (DNS rebinding), which could otherwise try PINs from a visitor's browser
bool hostOk(httpd_req_t *r)
{
    char h[72];
    const size_t n = httpd_req_get_hdr_value_len(r, "Host");
    if (!n)
        return true;
    if (n >= sizeof(h) || httpd_req_get_hdr_value_str(r, "Host", h, sizeof(h)) != ESP_OK)
        return false;
    return hxparse::localHost(h);
}

// the browser's address, as 16 bytes (IPv4 mapped into IPv6); false if the socket won't say
bool peerOf(httpd_req_t *r, uint8_t out[16])
{
    struct sockaddr_storage a;
    socklen_t n = sizeof(a);
    if (getpeername(httpd_req_to_sockfd(r), reinterpret_cast<struct sockaddr *>(&a), &n) != 0)
        return false;
    memset(out, 0, 16);
    if (a.ss_family == AF_INET6) {
        memcpy(out, &reinterpret_cast<const struct sockaddr_in6 *>(&a)->sin6_addr, 16);
        return true;
    }
    if (a.ss_family == AF_INET) {
        out[10] = out[11] = 0xff;
        memcpy(out + 12, &reinterpret_cast<const struct sockaddr_in *>(&a)->sin_addr, 4);
        return true;
    }
    return false;
}

// the same whatever the bytes: how much of a session token matched never shows in the time taken
bool sameBytes(const char *a, const char *b, size_t n)
{
    uint8_t d = 0;
    for (size_t i = 0; i < n; i++)
        d |= (uint8_t)(a[i] ^ b[i]);
    return d == 0;
}
esp_err_t sendJson(httpd_req_t *r, const char *status, const char *json)
{
    httpd_resp_set_status(r, status);
    httpd_resp_set_type(r, "application/json");
    httpd_resp_set_hdr(r, "Cache-Control", "no-store");
    return httpd_resp_send(r, json, HTTPD_RESP_USE_STRLEN);
}

// the session token in the "hx" cookie, if it is one of ours (and still fresh): its slot, or -1
int sessionOf(httpd_req_t *r)
{
    char c[640]; // other sites' cookies on the same address come along too: a short buffer read as "signed out"
    if (!hostOk(r) || httpd_req_get_hdr_value_str(r, "Cookie", c, sizeof(c)) != ESP_OK)
        return -1;
    const char *p = strstr(c, "hx=");
    while (p && p != c && p[-1] != ' ' && p[-1] != ';')
        p = strstr(p + 3, "hx=");
    if (!p)
        return -1;
    p += 3;
    if (strspn(p, "0123456789abcdef") != 32)
        return -1;
    int found = -1;
    xSemaphoreTake(lock, portMAX_DELAY);
    const uint32_t now = millis();
    for (int i = 0; i < 4; i++)
        if (ses[i].tok[0] && sameBytes(ses[i].tok, p, 32)) {
            if (now - ses[i].last < SESSION_MS) {
                ses[i].last = now;
                found = i;
            } else
                ses[i].tok[0] = 0; // expired
        }
    xSemaphoreGive(lock);
    return found;
}

// hands a query to the main loop and waits for its answer. took: whether the main loop took it (a RESTORE's data is
// then the main loop's to free, answered in time or not)
bool ask(const Query &q, std::string &out, uint32_t waitMs = 1500, bool *took = nullptr)
{
    xSemaphoreTake(one, portMAX_DELAY);
    xSemaphoreTake(ready, 0); // a late answer to a request that gave up
    xSemaphoreTake(lock, portMAX_DELAY);
    pending = q;
    reply = &out;
    waiting = true;
    taken = false;
    xSemaphoreGive(lock);
    const bool ok = xSemaphoreTake(ready, pdMS_TO_TICKS(waitMs)) == pdTRUE;
    xSemaphoreTake(lock, portMAX_DELAY);
    if (took)
        *took = taken;
    waiting = taken = false;
    reply = nullptr;
    xSemaphoreGive(lock);
    xSemaphoreGive(one);
    return ok;
}

uint32_t queryNum(const char *qs, const char *key)
{
    char v[16];
    return httpd_query_key_value(qs, key, v, sizeof(v)) == ESP_OK ? strtoul(v, nullptr, 10) : 0;
}

esp_err_t onFile(httpd_req_t *r)
{
    const File &f = files[(int)(intptr_t)r->user_ctx];
    headers(r);
    char inm[24];
    if (httpd_req_get_hdr_value_str(r, "If-None-Match", inm, sizeof(inm)) == ESP_OK && !strcmp(inm, f.etag)) {
        httpd_resp_set_status(r, "304 Not Modified");
        return httpd_resp_send(r, nullptr, 0);
    }
    httpd_resp_set_type(r, f.type);
    httpd_resp_set_hdr(r, "Content-Encoding", "gzip");
    httpd_resp_set_hdr(r, "Cache-Control", "no-cache"); // kept, but checked against the ETag each time
    httpd_resp_set_hdr(r, "ETag", f.etag);
    return httpd_resp_send(r, (const char *)f.gz, f.len);
}

esp_err_t onLogin(httpd_req_t *r)
{
    headers(r);
    if (!hostOk(r))
        return sendJson(r, "421 Misdirected Request", "{\"error\":\"Open the page by the node's own address\"}");
    char ct[40], body[80];
    if (httpd_req_get_hdr_value_str(r, "Content-Type", ct, sizeof(ct)) != ESP_OK || strncmp(ct, "application/json", 16))
        return sendJson(r, "415 Unsupported Media Type", "{\"error\":\"Send JSON\"}");
    if (r->content_len <= 0 || r->content_len >= sizeof(body))
        return sendJson(r, "400 Bad Request", "{\"error\":\"Bad request\"}");
    int n = httpd_req_recv(r, body, r->content_len);
    if (n <= 0)
        return sendJson(r, "400 Bad Request", "{\"error\":\"Bad request\"}");
    body[n] = 0;
    char given[8] = "";
    if (const char *p = strstr(body, "\"pin\"")) {
        p += 5;
        p += strspn(p, " :\"");
        if (strspn(p, "0123456789") == 6)
            memcpy(given, p, 6), given[6] = 0;
    }
    char resp[96];
    uint8_t ip[16];
    if (!peerOf(r, ip))
        return sendJson(r, "400 Bad Request", "{\"error\":\"Bad request\"}");
    xSemaphoreTake(lock, portMAX_DELAY);
    const uint32_t now = millis();
    Strike *st = nullptr, *spare = &strikes[0];
    for (auto &k : strikes) {
        if (k.fails && !memcmp(k.ip, ip, 16))
            st = &k;
        if (!k.fails || (spare->fails && now - k.at > now - spare->at)) // an empty entry, else the quietest
            spare = &k;
    }
    uint32_t until = st && st->until && (int32_t)(st->until - now) > 0 ? st->until : 0;
    if (allUntil && (int32_t)(allUntil - now) > 0 && (!until || (int32_t)(allUntil - until) > 0))
        until = allUntil;
    if (until) {
        const unsigned wait = (until - now + 999) / 1000;
        xSemaphoreGive(lock);
        snprintf(resp, sizeof(resp), "{\"error\":\"Too many wrong PINs.\",\"wait\":%u}", wait);
        return sendJson(r, "429 Too Many Requests", resp);
    }
    uint8_t diff = strlen(pin) != 6 || strlen(given) != 6;
    for (int i = 0; i < 6; i++) // the same time whatever the PIN
        diff |= (uint8_t)(pin[i] ^ given[i]);
    if (diff) {
        if (!st) {
            st = spare;
            memset(st, 0, sizeof(*st));
            memcpy(st->ip, ip, 16);
        }
        if (st->fails < 0xffff) // never wraps back to free tries
            st->fails++;
        st->at = now;
        if (st->fails >= 5) // a minute, then twice as long each time, up to 15 minutes
            st->until = now + std::min<uint32_t>(60000u << std::min<int>(st->fails - 5, 4), 900000u);
        if (now - hourFrom >= 3600000u) {
            hourFrom = now;
            hourFails = 0;
        }
        if (++hourFails >= 50) {
            allUntil = now + 900000u;
            hourFails = 0;
            hourFrom = now;
        }
        const bool all = allUntil && (int32_t)(allUntil - now) > 0;
        xSemaphoreGive(lock);
        hxlog::line(all ? "web page: many wrong PINs, sign-in locked for 15 minutes" : "web page: a sign-in failed");
        return sendJson(r, "401 Unauthorized", "{\"error\":\"That PIN didn't work.\"}");
    }
    if (st)
        memset(st, 0, sizeof(*st)); // this address is in: its count starts over (others' don't)
    int slot = 0;
    for (int i = 0; i < 4; i++) { // a free slot, or the one used longest ago
        if (!ses[i].tok[0]) {
            slot = i;
            break;
        }
        if (now - ses[i].last > now - ses[slot].last) // ages, so the millis() wrap after 49 days can't mislead
            slot = i;
    }
    uint8_t rnd[16];
    esp_fill_random(rnd, sizeof(rnd));
    for (int i = 0; i < 16; i++)
        snprintf(ses[slot].tok + i * 2, 3, "%02x", rnd[i]);
    ses[slot].last = now;
    char cookie[104];
    snprintf(cookie, sizeof(cookie), "hx=%s; Path=/; HttpOnly; SameSite=Strict; Max-Age=43200%s", ses[slot].tok,
             secure ? "; Secure" : "");
    xSemaphoreGive(lock);
    keepSessions();
    hxlog::line("web page: a browser signed in");
    httpd_resp_set_hdr(r, "Set-Cookie", cookie);
    return sendJson(r, "200 OK", "{\"ok\":true}");
}

esp_err_t onLogout(httpd_req_t *r)
{
    headers(r);
    const int s = sessionOf(r);
    if (s >= 0) {
        xSemaphoreTake(lock, portMAX_DELAY);
        ses[s].tok[0] = 0;
        xSemaphoreGive(lock);
        keepSessions();
    }
    httpd_resp_set_hdr(r, "Set-Cookie", secure ? "hx=; Path=/; HttpOnly; SameSite=Strict; Max-Age=0; Secure"
                                              : "hx=; Path=/; HttpOnly; SameSite=Strict; Max-Age=0");
    return sendJson(r, "200 OK", "{\"ok\":true}");
}

esp_err_t onState(httpd_req_t *r)
{
    headers(r);
    if (sessionOf(r) < 0)
        return sendJson(r, "401 Unauthorized", "{\"error\":\"Sign in\"}");
    Query q;
    q.kind = Query::STATE;
    char qs[96];
    if (httpd_req_get_url_query_str(r, qs, sizeof(qs)) == ESP_OK) {
        q.contacts = queryNum(qs, "cv");
        q.packets = queryNum(qs, "ps");
        q.msgs = queryNum(qs, "ms");
        q.hist = queryNum(qs, "hv");
    }
    std::string body;
    if (!ask(q, body))
        return sendJson(r, "503 Service Unavailable", "{\"error\":\"The node is busy, try again\"}");
    httpd_resp_set_type(r, "application/json");
    httpd_resp_set_hdr(r, "Cache-Control", "no-store");
    return httpd_resp_send(r, body.data(), body.size());
}

esp_err_t onLog(httpd_req_t *r)
{
    headers(r);
    if (sessionOf(r) < 0)
        return sendJson(r, "401 Unauthorized", "{\"error\":\"Sign in\"}");
    Query q;
    q.kind = Query::LOG;
    std::string body;
    if (!ask(q, body))
        return sendJson(r, "503 Service Unavailable", "{\"error\":\"The node is busy, try again\"}");
    httpd_resp_set_type(r, "text/plain; charset=utf-8");
    httpd_resp_set_hdr(r, "Cache-Control", "no-store");
    return httpd_resp_send(r, body.data(), body.size());
}
// a firmware update: the .update.bin as the body, from the signed-in page only (it alone sends X-Hoptics: a form on
// another site can't, and the cookie is SameSite=Strict too). Written to the other app slot as it arrives.
esp_err_t onUpdate(httpd_req_t *r)
{
    headers(r);
    if (sessionOf(r) < 0)
        return sendJson(r, "401 Unauthorized", "{\"error\":\"Sign in\"}");
    char x[4];
    if (httpd_req_get_hdr_value_str(r, "X-Hoptics", x, sizeof(x)) != ESP_OK)
        return sendJson(r, "403 Forbidden", "{\"error\":\"Send it from the Hoptics page\"}");
    static hxota::Upload up; // one at a time (the server has one task)
    const char *err = nullptr;
    if (r->content_len < 64 * 1024 || !hxota::begin(up, r->content_len, err)) {
        char b[160];
        snprintf(b, sizeof(b), "{\"error\":\"%s\"}", err ? err : "That file is too small to be firmware");
        return sendJson(r, "400 Bad Request", b);
    }
    hxlog::line("update: receiving %u KB from the web page", (unsigned)(r->content_len / 1024));
    uint8_t *buf = (uint8_t *)malloc(4096);
    size_t left = r->content_len;
    int timeouts = 0;
    while (buf && left && !err) {
        const int n = httpd_req_recv(r, (char *)buf, left < 4096 ? left : 4096);
        if (n == HTTPD_SOCK_ERR_TIMEOUT && ++timeouts < 5)
            continue;
        if (n <= 0) {
            err = "The upload stopped part way";
            break;
        }
        timeouts = 0;
        left -= n;
        hxota::write(up, buf, n, err);
    }
    free(buf);
    if (!err && left)
        err = "Out of memory";
    if (err || !hxota::finish(up, err)) {
        hxota::abort(up);
        hxlog::line("update: refused (%s)", err);
        char b[160];
        snprintf(b, sizeof(b), "{\"error\":\"%s\"}", err);
        return sendJson(r, "400 Bad Request", b);
    }
    return sendJson(r, "200 OK", "{\"ok\":true,\"confirm\":true}"); // installed only after a tap on the node's screen
}
// a channel message from the page: POST /api/send {"c":<channel>,"text":"..."}, or a post to a room server it is
// logged in to: {"r":"<key>","text":"..."}. Sent by the main loop, as from the screen, so it shows in the node's
// chats too.
esp_err_t onSend(httpd_req_t *r)
{
    headers(r);
    if (sessionOf(r) < 0)
        return sendJson(r, "401 Unauthorized", "{\"error\":\"Sign in\"}");
    char x[4], body[640];
    if (httpd_req_get_hdr_value_str(r, "X-Hoptics", x, sizeof(x)) != ESP_OK)
        return sendJson(r, "403 Forbidden", "{\"error\":\"Send it from the Hoptics page\"}");
    if (r->content_len <= 0 || r->content_len >= sizeof(body))
        return sendJson(r, "400 Bad Request", "{\"error\":\"That message is too long\"}");
    size_t got = 0;
    while (got < (size_t)r->content_len) {
        const int n = httpd_req_recv(r, body + got, r->content_len - got);
        if (n <= 0)
            return sendJson(r, "400 Bad Request", "{\"error\":\"Bad request\"}");
        got += n;
    }
    body[got] = 0;
    Query q;
    q.kind = Query::SEND;
    int ch = -1;
    bool tooLong = false;
    if (!hxparse::sendBody(body, body + got, ch, q.dm, q.key, q.text, sizeof(q.text), tooLong))
        return sendJson(r, "400 Bad Request", tooLong ? "{\"error\":\"That message is too long\"}" : "{\"error\":\"Bad request\"}");
    q.channel = q.dm ? 0 : (uint8_t)ch;
    std::string out;
    if (!ask(q, out))
        return sendJson(r, "503 Service Unavailable", "{\"error\":\"The node is busy, try again\"}");
    return sendJson(r, out.find("\"ok\"") != std::string::npos ? "200 OK" : "400 Bad Request", out.c_str());
}

// managing a repeater or room server from the page: POST /api/remote {"a":"login","k":"<12 hex>","pw":"..."}, or
// "a" one of status, neigh, acl, telem, close, or "cmd" with "x": a line for its command line. Done by the main loop,
// which owns the radio; the answers come later, read with GET /api/remote. The password is used once and dropped:
// it is never logged, kept or sent back.
static_assert(hxparse::RA_LOGIN == Query::A_LOGIN && hxparse::RA_STATUS == Query::A_STATUS && hxparse::RA_NEIGH == Query::A_NEIGH &&
                  hxparse::RA_ACL == Query::A_ACL && hxparse::RA_TELEM == Query::A_TELEM && hxparse::RA_CMD == Query::A_CMD &&
                  hxparse::RA_CLOSE == Query::A_CLOSE,
              "remote actions");
esp_err_t onRemote(httpd_req_t *r)
{
    headers(r);
    if (sessionOf(r) < 0)
        return sendJson(r, "401 Unauthorized", "{\"error\":\"Sign in\"}");
    char x[4], body[400];
    if (httpd_req_get_hdr_value_str(r, "X-Hoptics", x, sizeof(x)) != ESP_OK)
        return sendJson(r, "403 Forbidden", "{\"error\":\"Send it from the Hoptics page\"}");
    if (r->content_len <= 0 || r->content_len >= sizeof(body))
        return sendJson(r, "400 Bad Request", "{\"error\":\"Bad request\"}");
    size_t got = 0;
    while (got < (size_t)r->content_len) {
        const int n = httpd_req_recv(r, body + got, r->content_len - got);
        if (n <= 0) {
            memset(body, 0, sizeof(body)); // may hold part of a password
            return sendJson(r, "400 Bad Request", "{\"error\":\"Bad request\"}");
        }
        got += n;
    }
    body[got] = 0;
    Query q;
    q.kind = Query::REMOTE;
    if (!hxparse::remoteBody(body, body + got, q.action, q.key, q.text, sizeof(q.text))) {
        memset(body, 0, sizeof(body)); // may hold a password
        return sendJson(r, "400 Bad Request", "{\"error\":\"Bad request\"}");
    }
    memset(body, 0, sizeof(body));
    std::string out;
    const bool asked = ask(q, out);
    memset(q.text, 0, sizeof(q.text));
    if (!asked)
        return sendJson(r, "503 Service Unavailable", "{\"error\":\"The node is busy, try again\"}");
    return sendJson(r, out.find("\"ok\"") != std::string::npos ? "200 OK" : "400 Bad Request", out.c_str());
}

esp_err_t onRemoteState(httpd_req_t *r)
{
    headers(r);
    if (sessionOf(r) < 0)
        return sendJson(r, "401 Unauthorized", "{\"error\":\"Sign in\"}");
    Query q;
    q.kind = Query::REMOTE_STATE;
    std::string body;
    if (!ask(q, body))
        return sendJson(r, "503 Service Unavailable", "{\"error\":\"The node is busy, try again\"}");
    httpd_resp_set_type(r, "application/json");
    httpd_resp_set_hdr(r, "Cache-Control", "no-store");
    return httpd_resp_send(r, body.data(), body.size());
}

// the node's own settings, so a board with no screen can be set up from the page: POST /api/settings
// {"name":"...","radio":{"freq":,"bw":,"sf":,"cr":,"tx":},"hash":0-2,"feed":true|false} or {"feedServer":"...","feedRegion":"SMF"} (hx_parse.h). Applied by the main loop, which
// owns them, all or nothing: the radio first (the board's power limit can still turn it down), then the rest
esp_err_t onSettings(httpd_req_t *r)
{
    headers(r);
    if (sessionOf(r) < 0)
        return sendJson(r, "401 Unauthorized", "{\"error\":\"Sign in\"}");
    char x[4], body[256];
    if (httpd_req_get_hdr_value_str(r, "X-Hoptics", x, sizeof(x)) != ESP_OK)
        return sendJson(r, "403 Forbidden", "{\"error\":\"Send it from the Hoptics page\"}");
    if (r->content_len <= 0 || r->content_len >= sizeof(body))
        return sendJson(r, "400 Bad Request", "{\"error\":\"Bad request\"}");
    size_t got = 0;
    while (got < (size_t)r->content_len) {
        const int n = httpd_req_recv(r, body + got, r->content_len - got);
        if (n <= 0)
            return sendJson(r, "400 Bad Request", "{\"error\":\"Bad request\"}");
        got += n;
    }
    body[got] = 0;
    hxparse::Settings st;
    if (!hxparse::settingsBody(body, body + got, st))
        return sendJson(r, "400 Bad Request", "{\"error\":\"Those settings aren't valid\"}");
    Query q;
    q.kind = Query::NODE_SET;
    q.hasName = st.hasName;
    if (st.hasName)
        memcpy(q.text, st.name, sizeof(st.name)); // NUL-terminated by the parser; text is bigger
    q.hasServer = st.hasServer;
    if (st.hasServer)
        memcpy(q.text, st.server, sizeof(st.server)); // the parser refuses it together with a name
    static_assert(sizeof(st.server) <= sizeof(q.text), "the server must fit the query");
    q.hasRegion = st.hasRegion;
    static_assert(sizeof(st.region) == sizeof(q.region), "the regions must fit the query");
    memcpy(q.region, st.region, sizeof(q.region));
    q.hasRadio = st.hasRadio;
    q.freq = st.freq, q.bw = st.bw, q.sf = st.sf, q.cr = st.cr, q.tx = st.tx, q.hash = st.hash, q.feed = st.feed;
    std::string out;
    if (!ask(q, out))
        return sendJson(r, "503 Service Unavailable", "{\"error\":\"The node is busy, try again\"}");
    return sendJson(r, out.find("\"ok\"") != std::string::npos ? "200 OK" : "400 Bad Request", out.c_str());
}

// send this node's advert: POST /api/advert {"flood":true|false}. The main loop sends it (and spaces them out)
esp_err_t onAdvert(httpd_req_t *r)
{
    headers(r);
    if (sessionOf(r) < 0)
        return sendJson(r, "401 Unauthorized", "{\"error\":\"Sign in\"}");
    char x[4], body[64];
    if (httpd_req_get_hdr_value_str(r, "X-Hoptics", x, sizeof(x)) != ESP_OK)
        return sendJson(r, "403 Forbidden", "{\"error\":\"Send it from the Hoptics page\"}");
    if (r->content_len <= 0 || r->content_len >= sizeof(body))
        return sendJson(r, "400 Bad Request", "{\"error\":\"Bad request\"}");
    size_t got = 0;
    while (got < (size_t)r->content_len) {
        const int n = httpd_req_recv(r, body + got, r->content_len - got);
        if (n <= 0)
            return sendJson(r, "400 Bad Request", "{\"error\":\"Bad request\"}");
        got += n;
    }
    body[got] = 0;
    Query q;
    q.kind = Query::ADVERT;
    if (!hxparse::advertBody(body, body + got, q.flood))
        return sendJson(r, "400 Bad Request", "{\"error\":\"Bad request\"}");
    std::string out;
    if (!ask(q, out))
        return sendJson(r, "503 Service Unavailable", "{\"error\":\"The node is busy, try again\"}");
    return sendJson(r, out.find("\"ok\"") != std::string::npos ? "200 OK" : "429 Too Many Requests", out.c_str());
}

// Reach's lookups (hx_reachpath.h): the page can't ask a CoreScope server itself, they refuse other sites. POST
// /api/reach {"k":"packet","a":"<hash>"} answers {"id":n}; GET /api/reach?id=n answers 202 while it runs, then the
// server's JSON once (the page checks every field, reach.js), or 502 with the reason. The page never gives an address:
// it is built here from checked values, on the server the owner set. Run by the feed's task (hx_feed.h)
char reachServer[96] = ""; // under the lock
esp_err_t onReachAsk(httpd_req_t *r)
{
    headers(r);
    if (sessionOf(r) < 0)
        return sendJson(r, "401 Unauthorized", "{\"error\":\"Sign in\"}");
    static char body[512], arg[440], path[hxreach::kReachPath]; // the server's one task: too much for its stack
    char x[4], kind[12], url[sizeof(reachServer)];
    if (httpd_req_get_hdr_value_str(r, "X-Hoptics", x, sizeof(x)) != ESP_OK)
        return sendJson(r, "403 Forbidden", "{\"error\":\"Send it from the Hoptics page\"}");
    if (r->content_len <= 0 || r->content_len >= sizeof(body))
        return sendJson(r, "400 Bad Request", "{\"error\":\"Bad request\"}");
    size_t got = 0;
    while (got < (size_t)r->content_len) {
        const int n = httpd_req_recv(r, body + got, r->content_len - got);
        if (n <= 0)
            return sendJson(r, "400 Bad Request", "{\"error\":\"Bad request\"}");
        got += n;
    }
    int days;
    if (!hxparse::reachBody(body, body + got, kind, sizeof(kind), arg, sizeof(arg), days) ||
        !hxreach::reachPath(kind, arg, days, path, sizeof(path)))
        return sendJson(r, "400 Bad Request", "{\"error\":\"Bad request\"}");
    xSemaphoreTake(lock, portMAX_DELAY);
    memcpy(url, reachServer, sizeof(url));
    xSemaphoreGive(lock);
    if (!url[0])
        return sendJson(r, "409 Conflict", "{\"error\":\"No server is set\"}");
    const uint32_t id = hxfeed::ask(hxfeed::PAGE, url, path);
    if (!id)
        return sendJson(r, "429 Too Many Requests", "{\"error\":\"Another lookup is running\"}");
    char out[24];
    snprintf(out, sizeof(out), "{\"id\":%lu}", (unsigned long)id);
    return sendJson(r, "200 OK", out);
}
esp_err_t onReach(httpd_req_t *r)
{
    headers(r);
    if (sessionOf(r) < 0)
        return sendJson(r, "401 Unauthorized", "{\"error\":\"Sign in\"}");
    char q[24], v[12] = "", e[64] = "";
    if (httpd_req_get_url_query_str(r, q, sizeof(q)) == ESP_OK)
        httpd_query_key_value(q, "id", v, sizeof(v));
    char *b = nullptr;
    size_t n = 0;
    const int s = hxfeed::take(hxfeed::PAGE, (uint32_t)strtoul(v, nullptr, 10), &b, &n, e, sizeof(e));
    if (!s)
        return sendJson(r, "202 Accepted", "{\"busy\":true}");
    if (s < 0) {
        std::string o = "{\"error\":";
        hxparse::jsonString(o, e);
        return sendJson(r, "502 Bad Gateway", (o + "}").c_str());
    }
    httpd_resp_set_type(r, "application/json");
    httpd_resp_set_hdr(r, "Cache-Control", "no-store");
    const esp_err_t sent = httpd_resp_send(r, b, n);
    free(b);
    return sent;
}

// one trace packet along a route: POST /api/trace {"p":"a451a4"}; GET /api/trace says how it went. Sent and matched by
// the main loop, which owns the radio (one at a time)
esp_err_t onTrace(httpd_req_t *r)
{
    headers(r);
    if (sessionOf(r) < 0)
        return sendJson(r, "401 Unauthorized", "{\"error\":\"Sign in\"}");
    char x[4], body[64];
    if (httpd_req_get_hdr_value_str(r, "X-Hoptics", x, sizeof(x)) != ESP_OK)
        return sendJson(r, "403 Forbidden", "{\"error\":\"Send it from the Hoptics page\"}");
    if (r->content_len <= 0 || r->content_len >= sizeof(body))
        return sendJson(r, "400 Bad Request", "{\"error\":\"Bad request\"}");
    size_t got = 0;
    while (got < (size_t)r->content_len) {
        const int n = httpd_req_recv(r, body + got, r->content_len - got);
        if (n <= 0)
            return sendJson(r, "400 Bad Request", "{\"error\":\"Bad request\"}");
        got += n;
    }
    Query q;
    q.kind = Query::TRACE;
    if (!hxparse::traceBody(body, body + got, q.codes, q.num))
        return sendJson(r, "400 Bad Request", "{\"error\":\"Bad request\"}");
    std::string out;
    if (!ask(q, out))
        return sendJson(r, "503 Service Unavailable", "{\"error\":\"The node is busy, try again\"}");
    return sendJson(r, out.find("\"ok\"") != std::string::npos ? "200 OK" : "429 Too Many Requests", out.c_str());
}
esp_err_t onTraceState(httpd_req_t *r)
{
    headers(r);
    if (sessionOf(r) < 0)
        return sendJson(r, "401 Unauthorized", "{\"error\":\"Sign in\"}");
    Query q;
    q.kind = Query::TRACE_STATE;
    std::string out;
    if (!ask(q, out))
        return sendJson(r, "503 Service Unavailable", "{\"error\":\"The node is busy, try again\"}");
    return sendJson(r, "200 OK", out.c_str());
}

// Chasqui, the Team tab: GET /api/chq (the team as this radio sees it) and POST /api/chq (an action, hxparse::chqBody).
// Done by the main loop, which owns the team. The team code is in neither: joining, leaving and showing the code stay on
// the radio's screen
esp_err_t onChq(httpd_req_t *r)
{
    headers(r);
    if (sessionOf(r) < 0)
        return sendJson(r, "401 Unauthorized", "{\"error\":\"Sign in\"}");
    Query q;
    q.kind = Query::CHQ;
    std::string out;
    if (!ask(q, out))
        return sendJson(r, "503 Service Unavailable", "{\"error\":\"The node is busy, try again\"}");
    return sendJson(r, "200 OK", out.c_str());
}
esp_err_t onChqDo(httpd_req_t *r)
{
    headers(r);
    if (sessionOf(r) < 0)
        return sendJson(r, "401 Unauthorized", "{\"error\":\"Sign in\"}");
    char x[4], body[256];
    if (httpd_req_get_hdr_value_str(r, "X-Hoptics", x, sizeof(x)) != ESP_OK)
        return sendJson(r, "403 Forbidden", "{\"error\":\"Send it from the Hoptics page\"}");
    if (r->content_len <= 0 || r->content_len >= sizeof(body))
        return sendJson(r, "400 Bad Request", "{\"error\":\"Bad request\"}");
    size_t got = 0;
    while (got < (size_t)r->content_len) {
        const int n = httpd_req_recv(r, body + got, r->content_len - got);
        if (n <= 0)
            return sendJson(r, "400 Bad Request", "{\"error\":\"Bad request\"}");
        got += n;
    }
    body[got] = 0;
    Query q;
    q.kind = Query::CHQ_DO;
    if (!hxparse::chqBody(body, body + got, q.op, q.num, q.text, 64))
        return sendJson(r, "400 Bad Request", "{\"error\":\"Bad request\"}");
    std::string out;
    if (!ask(q, out))
        return sendJson(r, "503 Service Unavailable", "{\"error\":\"The node is busy, try again\"}");
    return sendJson(r, out.find("\"ok\"") != std::string::npos ? "200 OK" : "409 Conflict", out.c_str());
}

// join a #hashtag channel: POST /api/channel {"name":"#test"}. Done by the main loop, which owns the channels
esp_err_t onJoin(httpd_req_t *r)
{
    headers(r);
    if (sessionOf(r) < 0)
        return sendJson(r, "401 Unauthorized", "{\"error\":\"Sign in\"}");
    char x[4], body[128];
    if (httpd_req_get_hdr_value_str(r, "X-Hoptics", x, sizeof(x)) != ESP_OK)
        return sendJson(r, "403 Forbidden", "{\"error\":\"Send it from the Hoptics page\"}");
    if (r->content_len <= 0 || r->content_len >= sizeof(body))
        return sendJson(r, "400 Bad Request", "{\"error\":\"Bad request\"}");
    size_t got = 0;
    while (got < (size_t)r->content_len) {
        const int n = httpd_req_recv(r, body + got, r->content_len - got);
        if (n <= 0)
            return sendJson(r, "400 Bad Request", "{\"error\":\"Bad request\"}");
        got += n;
    }
    body[got] = 0;
    Query q;
    q.kind = Query::JOIN;
    const char *t = strstr(body, "\"name\"");
    if (!t)
        return sendJson(r, "400 Bad Request", "{\"error\":\"Bad request\"}");
    t += 6;
    t += strspn(t, " :");
    if (*t != '"' || !hxparse::jsonText(t + 1, q.text, 32) || !q.text[0])
        return sendJson(r, "400 Bad Request", "{\"error\":\"That name is too long\"}");
    std::string out;
    if (!ask(q, out))
        return sendJson(r, "503 Service Unavailable", "{\"error\":\"The node is busy, try again\"}");
    return sendJson(r, out.find("\"ok\"") != std::string::npos ? "200 OK" : "400 Bad Request", out.c_str());
}

// one map tile from the user's own tile pack: POST /api/tile?z=&x=&y= with the PNG as the body
esp_err_t onTile(httpd_req_t *r)
{
    headers(r);
    if (sessionOf(r) < 0)
        return sendJson(r, "401 Unauthorized", "{\"error\":\"Sign in\"}");
    char x[4], qs[48];
    if (httpd_req_get_hdr_value_str(r, "X-Hoptics", x, sizeof(x)) != ESP_OK)
        return sendJson(r, "403 Forbidden", "{\"error\":\"Send it from the Hoptics page\"}");
    if (httpd_req_get_url_query_str(r, qs, sizeof(qs)) != ESP_OK || r->content_len < 64 || r->content_len > 192 * 1024)
        return sendJson(r, "400 Bad Request", "{\"error\":\"Not a map tile\"}");
    uint8_t *png = (uint8_t *)heap_caps_malloc(r->content_len, MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
    if (!png && r->content_len <= 16 * 1024) // internal RAM is for Wi-Fi and TLS: only a small tile may use it
        png = (uint8_t *)heap_caps_malloc(r->content_len, MALLOC_CAP_INTERNAL | MALLOC_CAP_8BIT);
    if (!png)
        return sendJson(r, "503 Service Unavailable", "{\"error\":\"Busy, try again\"}");
    size_t got = 0;
    int timeouts = 0;
    while (got < r->content_len) {
        const int n = httpd_req_recv(r, (char *)png + got, r->content_len - got);
        if (n == HTTPD_SOCK_ERR_TIMEOUT && ++timeouts < 5) // a browser that stops sending can't hold the server's one task
            continue;
        if (n <= 0)
            break;
        timeouts = 0;
        got += n;
    }
    hoptics::TileMap::ImportResult res = hoptics::TileMap::BAD;
    if (got == r->content_len)
        res = hoptics::TileMap::get().importTile((uint8_t)queryNum(qs, "z"), queryNum(qs, "x"), queryNum(qs, "y"), png, got, 8000);
    free(png);
    switch (res) {
    case hoptics::TileMap::IMPORTED:
        return sendJson(r, "200 OK", "{\"ok\":true}");
    case hoptics::TileMap::FULL:
        return sendJson(r, "507 Insufficient Storage", "{\"error\":\"The node's map store is full\"}");
    case hoptics::TileMap::BUSY:
        return sendJson(r, "503 Service Unavailable", "{\"error\":\"Busy, try again\"}");
    default:
        return sendJson(r, "400 Bad Request", "{\"error\":\"Not a PNG map tile\"}");
    }
}

esp_err_t onTilesClear(httpd_req_t *r)
{
    headers(r);
    if (sessionOf(r) < 0)
        return sendJson(r, "401 Unauthorized", "{\"error\":\"Sign in\"}");
    char x[4];
    if (httpd_req_get_hdr_value_str(r, "X-Hoptics", x, sizeof(x)) != ESP_OK)
        return sendJson(r, "403 Forbidden", "{\"error\":\"Send it from the Hoptics page\"}");
    hoptics::TileMap::get().clearSaved();
    hxlog::line("web page: saved map tiles cleared");
    return sendJson(r, "200 OK", "{\"ok\":true}");
}

// the site check ("do I need a filter?", hx_sitecheck.h). GET /api/site: the latest report. POST /api/site/run: start
// one, from the signed-in page only (X-Hoptics); the main loop runs it a moment later and the page asks for the report
esp_err_t onSite(httpd_req_t *r)
{
    headers(r);
    if (sessionOf(r) < 0)
        return sendJson(r, "401 Unauthorized", "{\"error\":\"Sign in\"}");
    Query q;
    q.kind = Query::SITE;
    std::string body;
    if (!ask(q, body))
        return sendJson(r, "503 Service Unavailable", "{\"error\":\"The node is busy, try again\"}");
    httpd_resp_set_type(r, "application/json");
    httpd_resp_set_hdr(r, "Cache-Control", "no-store");
    return httpd_resp_send(r, body.data(), body.size());
}
esp_err_t onSiteRun(httpd_req_t *r)
{
    headers(r);
    char x[4];
    if (sessionOf(r) < 0)
        return sendJson(r, "401 Unauthorized", "{\"error\":\"Sign in\"}");
    if (httpd_req_get_hdr_value_str(r, "X-Hoptics", x, sizeof(x)) != ESP_OK)
        return sendJson(r, "403 Forbidden", "{\"error\":\"Send it from the Hoptics page\"}");
    Query q;
    q.kind = Query::SITE_RUN;
    std::string out;
    if (!ask(q, out))
        return sendJson(r, "503 Service Unavailable", "{\"error\":\"The node is busy, try again\"}");
    return sendJson(r, out.find("\"ok\"") != std::string::npos ? "200 OK" : "429 Too Many Requests", out.c_str());
}

// ---- the microSD card's files (the page's Files tab). Signed-in pages only, changes only from the page itself
// (X-Hoptics), and only inside the card: every path goes through hxparse::cleanPath. Card work is done by the main loop
// a piece at a time (hxsd::run), so a big file never holds the bus for long. The server has one task: the static
// buffers below are its own
bool allowed(httpd_req_t *r, bool change, esp_err_t &res)
{
    headers(r);
    char x[4];
    if (sessionOf(r) < 0)
        res = sendJson(r, "401 Unauthorized", "{\"error\":\"Sign in\"}");
    else if (change && httpd_req_get_hdr_value_str(r, "X-Hoptics", x, sizeof(x)) != ESP_OK)
        res = sendJson(r, "403 Forbidden", "{\"error\":\"Send it from the Hoptics page\"}");
    else if (!hxsd::mounted())
        res = sendJson(r, "404 Not Found", "{\"error\":\"There is no card in the node\"}");
    else
        return true;
    return false;
}

// ?path= as a path on the card (FatFS's name for it in fat); false: missing, or not a plain path on the card
bool cardPath(httpd_req_t *r, char *path, size_t n, char *fat, size_t fn)
{
    static char qs[512], raw[384], dec[256];
    if (httpd_req_get_url_query_str(r, qs, sizeof(qs)) != ESP_OK || httpd_query_key_value(qs, "path", raw, sizeof(raw)) != ESP_OK ||
        !hxparse::urlDecode(raw, dec, sizeof(dec)) || !hxparse::cleanPath(dec, path, n))
        return false;
    hxsd::fatPath(fat, fn, path);
    return true;
}
uint32_t queryOf(httpd_req_t *r, const char *key)
{
    static char qs[512];
    return httpd_req_get_url_query_str(r, qs, sizeof(qs)) == ESP_OK ? queryNum(qs, key) : 0;
}
esp_err_t notPath(httpd_req_t *r) { return sendJson(r, "400 Bad Request", "{\"error\":\"That isn't a path on the card\"}"); }
esp_err_t cardBusy(httpd_req_t *r) { return sendJson(r, "503 Service Unavailable", "{\"error\":\"The node is busy, try again\"}"); }
FIL *newFile(void) { return (FIL *)heap_caps_malloc(sizeof(FIL), MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT); } // ~4 KB
uint8_t *newChunk(void) { return (uint8_t *)heap_caps_malloc(8192, MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT); }

// GET /api/files?path=/maps&from=0: a folder, 200 entries at a time, with the card's size and free space
esp_err_t onFiles(httpd_req_t *r)
{
    esp_err_t res;
    if (!allowed(r, false, res))
        return res;
    char path[200], fat[208];
    if (!cardPath(r, path, sizeof(path), fat, sizeof(fat)))
        return notPath(r);
    const uint32_t from = queryOf(r, "from");
    std::string items;
    bool open = false, more = false;
    uint32_t n = 0;
    if (!hxsd::run([&] {
            FF_DIR d;
            FILINFO fi;
            if (f_opendir(&d, fat) != FR_OK)
                return;
            open = true;
            for (uint32_t i = 0; f_readdir(&d, &fi) == FR_OK && fi.fname[0]; i++) {
                if (i < from)
                    continue;
                if (n == 200) {
                    more = true;
                    break;
                }
                items += n++ ? ",{\"n\":" : "{\"n\":";
                hxparse::jsonString(items, fi.fname);
                char b[96];
                // FAT keeps local time in two words: 7 bits of year from 1980, month, day; hours, minutes, seconds / 2
                snprintf(b, sizeof(b), ",\"d\":%s,\"s\":%lu,\"t\":\"%04u-%02u-%02u %02u:%02u\"}", (fi.fattrib & AM_DIR) ? "true" : "false",
                         (unsigned long)fi.fsize, 1980u + (fi.fdate >> 9), (fi.fdate >> 5) & 15u, fi.fdate & 31u,
                         (unsigned)(fi.ftime >> 11), (fi.ftime >> 5) & 63u);
                items += b;
            }
            f_closedir(&d);
        }))
        return cardBusy(r);
    if (!open)
        return sendJson(r, "404 Not Found", "{\"error\":\"That folder isn't on the card\"}");
    std::string o = "{\"path\":";
    hxparse::jsonString(o, path);
    char b[128];
    snprintf(b, sizeof(b), ",\"totalKB\":%lu,\"freeKB\":%lu,\"more\":%s,\"next\":%lu,\"items\":[", (unsigned long)(hxsd::totalBytes() >> 10),
             (unsigned long)(hxsd::freeBytes() >> 10), more ? "true" : "false", (unsigned long)(from + n));
    o += b;
    o += items;
    o += "]}";
    httpd_resp_set_type(r, "application/json");
    httpd_resp_set_hdr(r, "Cache-Control", "no-store");
    return httpd_resp_send(r, o.data(), o.size());
}

// GET /api/files/get?path=: the file, 8 KB per card job, always as a download (never shown by the browser)
esp_err_t onFileGet(httpd_req_t *r)
{
    esp_err_t res;
    if (!allowed(r, false, res))
        return res;
    static char path[200], fat[208], cd[300];
    if (!cardPath(r, path, sizeof(path), fat, sizeof(fat)) || !strcmp(path, "/"))
        return notPath(r);
    FIL *f = newFile();
    uint8_t *buf = newChunk();
    bool open = false;
    if (!f || !buf || !hxsd::run([&] { open = f_open(f, fat, FA_READ) == FR_OK; })) {
        free(f);
        free(buf);
        return cardBusy(r);
    }
    if (!open) {
        free(f);
        free(buf);
        return sendJson(r, "404 Not Found", "{\"error\":\"That file isn't on the card\"}");
    }
    // the name as plain ASCII for the Save dialog (anything else becomes _)
    size_t k = snprintf(cd, sizeof(cd), "attachment; filename=\"");
    for (const char *p = hxparse::baseName(path); *p && k < sizeof(cd) - 3; p++)
        cd[k++] = (*p >= 0x20 && *p < 0x7f && *p != '"' && *p != '\\') ? *p : '_';
    cd[k++] = '"';
    cd[k] = 0;
    httpd_resp_set_type(r, "application/octet-stream");
    httpd_resp_set_hdr(r, "Content-Disposition", cd);
    httpd_resp_set_hdr(r, "Cache-Control", "no-store");
    res = ESP_OK;
    for (;;) {
        UINT got = 0;
        bool ok = false;
        if (!hxsd::run([&] { ok = f_read(f, buf, 8192, &got) == FR_OK; }) || !ok) {
            res = ESP_FAIL; // cut short: the browser sees an incomplete download
            break;
        }
        if (!got)
            break;
        if (httpd_resp_send_chunk(r, (const char *)buf, got) != ESP_OK) {
            res = ESP_FAIL; // the browser went away
            break;
        }
    }
    if (!hxsd::run([&] { f_close(f); }))
        f_close(f); // a file opened for reading closes without touching the card
    free(f);
    free(buf);
    if (res == ESP_OK)
        httpd_resp_send_chunk(r, nullptr, 0);
    return res;
}

// POST /api/files/put?path=/maps/a.png[&replace=1], the file as the body: written 8 KB per card job as it arrives
esp_err_t onFilePut(httpd_req_t *r)
{
    esp_err_t res;
    if (!allowed(r, true, res))
        return res;
    static char path[200], fat[208];
    if (!cardPath(r, path, sizeof(path), fat, sizeof(fat)) || !strcmp(path, "/"))
        return notPath(r);
    if ((uint64_t)r->content_len + (1u << 20) > hxsd::freeBytes()) // and a megabyte to spare
        return sendJson(r, "507 Insufficient Storage", "{\"error\":\"There isn't room on the card for that\"}");
    const BYTE mode = FA_WRITE | (queryOf(r, "replace") ? FA_CREATE_ALWAYS : FA_CREATE_NEW);
    FIL *f = newFile();
    uint8_t *buf = newChunk();
    FRESULT fr = FR_INT_ERR;
    if (!f || !buf || !hxsd::run([&] { fr = f_open(f, fat, mode); })) {
        free(f);
        free(buf);
        return cardBusy(r);
    }
    if (fr != FR_OK) {
        free(f);
        free(buf);
        return fr == FR_EXIST ? sendJson(r, "409 Conflict", "{\"error\":\"There is already a file with that name\"}")
                              : sendJson(r, "400 Bad Request", "{\"error\":\"That file can't be made there\"}");
    }
    const char *err = nullptr;
    size_t left = r->content_len;
    int timeouts = 0;
    while (left && !err) {
        const int n = httpd_req_recv(r, (char *)buf, left < 8192 ? left : 8192);
        if (n == HTTPD_SOCK_ERR_TIMEOUT && ++timeouts < 5)
            continue;
        if (n <= 0) {
            err = "The upload stopped part way";
            break;
        }
        timeouts = 0;
        left -= n;
        UINT wrote = 0;
        uint32_t took = 0;
        if (!hxsd::run([&] {
                took = millis();
                fr = f_write(f, buf, (UINT)n, &wrote);
                took = millis() - took;
            }))
            err = "The node was too busy to keep up";
        else if (fr != FR_OK || wrote != (UINT)n) {
            err = "The card is full, or couldn't be written";
            // the browser may go on sending after this, so its progress bar doesn't show where it stopped
            hxlog::line("files: card write failed (FatFS %d, %u of %d bytes) %lu KB into the file, after %lu ms", (int)fr,
                        (unsigned)wrote, n, (unsigned long)((r->content_len - left - n) >> 10), (unsigned long)took);
        }
    }
    bool closed = false;
    for (int i = 0; i < 3 && !closed; i++) // it must be closed (its last piece is written then)
        closed = hxsd::run([&] {
            fr = f_close(f);
            if (fr != FR_OK)
                hxlog::line("files: closing the file on the card failed (FatFS %d)", (int)fr);
            if (err)
                f_unlink(fat); // nothing half-written left behind
        });
    free(f);
    free(buf);
    if (!err && !closed)
        err = "The node was too busy to finish the file";
    if (err) {
        char b[96];
        snprintf(b, sizeof(b), "{\"error\":\"%s\"}", err);
        return sendJson(r, "400 Bad Request", b);
    }
    return sendJson(r, "200 OK", "{\"ok\":true}");
}

// POST /api/files/mkdir?path= and /api/files/delete?path= (a file, or a folder that is empty)
esp_err_t fileChange(httpd_req_t *r, bool make)
{
    esp_err_t res;
    if (!allowed(r, true, res))
        return res;
    char path[200], fat[208];
    if (!cardPath(r, path, sizeof(path), fat, sizeof(fat)) || !strcmp(path, "/"))
        return notPath(r);
    FRESULT fr = FR_INT_ERR;
    if (!hxsd::run([&] { fr = make ? f_mkdir(fat) : f_unlink(fat); }))
        return cardBusy(r);
    switch (fr) {
    case FR_OK:
        return sendJson(r, "200 OK", "{\"ok\":true}");
    case FR_EXIST:
        return sendJson(r, "409 Conflict", "{\"error\":\"There is already something with that name\"}");
    case FR_NO_FILE:
    case FR_NO_PATH:
        return sendJson(r, "404 Not Found", "{\"error\":\"That isn't on the card\"}");
    case FR_DENIED:
        return sendJson(r, "409 Conflict", make ? "{\"error\":\"The card is full\"}" : "{\"error\":\"Only an empty folder can be deleted\"}");
    default:
        return sendJson(r, "400 Bad Request", "{\"error\":\"The card couldn't do that\"}");
    }
}
esp_err_t onMkdir(httpd_req_t *r) { return fileChange(r, true); }
esp_err_t onDelete(httpd_req_t *r) { return fileChange(r, false); }

// ---- backup and restore: POST /api/backup makes one (on the card too, when there is one); POST /api/restore with a
// backup as the body brings back the parts asked for (?contacts=1&channels=1&settings=1). Both by the main loop
esp_err_t onBackup(httpd_req_t *r)
{
    headers(r);
    char x[4];
    if (sessionOf(r) < 0)
        return sendJson(r, "401 Unauthorized", "{\"error\":\"Sign in\"}");
    if (httpd_req_get_hdr_value_str(r, "X-Hoptics", x, sizeof(x)) != ESP_OK)
        return sendJson(r, "403 Forbidden", "{\"error\":\"Send it from the Hoptics page\"}");
    Query q;
    q.kind = Query::BACKUP;
    q.parts = queryOf(r, "keys") ? Query::KEYS : 0; // private channel keys only when the page asks (#5)
    std::string out;
    if (!ask(q, out, 8000))
        return cardBusy(r);
    return sendJson(r, out.find("\"ok\"") == 1 ? "200 OK" : "500 Internal Server Error", out.c_str());
}

esp_err_t onRestore(httpd_req_t *r)
{
    headers(r);
    char x[4];
    if (sessionOf(r) < 0)
        return sendJson(r, "401 Unauthorized", "{\"error\":\"Sign in\"}");
    if (httpd_req_get_hdr_value_str(r, "X-Hoptics", x, sizeof(x)) != ESP_OK)
        return sendJson(r, "403 Forbidden", "{\"error\":\"Send it from the Hoptics page\"}");
    if (r->content_len < 2 || r->content_len > 512 * 1024)
        return sendJson(r, "400 Bad Request", "{\"error\":\"That isn't a Hoptics backup\"}");
    Query q;
    q.kind = Query::RESTORE;
    q.parts = (queryOf(r, "contacts") ? Query::CONTACTS : 0) | (queryOf(r, "channels") ? Query::CHANNELS : 0) |
              (queryOf(r, "settings") ? Query::SETTINGS : 0);
    q.len = r->content_len;
    q.data = (char *)heap_caps_malloc(q.len + 1, MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
    if (!q.data)
        return sendJson(r, "503 Service Unavailable", "{\"error\":\"Out of memory\"}");
    size_t got = 0;
    int timeouts = 0;
    while (got < q.len) {
        const int n = httpd_req_recv(r, q.data + got, q.len - got);
        if (n == HTTPD_SOCK_ERR_TIMEOUT && ++timeouts < 5)
            continue;
        if (n <= 0)
            break;
        got += n;
    }
    if (got < q.len) {
        free(q.data);
        return sendJson(r, "400 Bad Request", "{\"error\":\"The upload stopped part way\"}");
    }
    q.data[q.len] = 0;
    std::string out;
    bool took = false;
    const bool ok = ask(q, out, 10000, &took);
    if (!took)
        free(q.data); // never reached the main loop (it frees what it takes)
    if (!ok)
        return cardBusy(r);
    return sendJson(r, out.find("\"ok\"") == 1 ? "200 OK" : "400 Bad Request", out.c_str());
}
// HTTPS: the node's certificate, to trust it once on a phone or computer (no sign-in: it is public)
esp_err_t onCert(httpd_req_t *r)
{
    size_t n;
    const uint8_t *d = hxtls::certDer(n);
    if (!d)
        return httpd_resp_send_404(r);
    httpd_resp_set_type(r, "application/x-x509-ca-cert");
    httpd_resp_set_hdr(r, "Content-Disposition", "attachment; filename=\"hoptics.crt\"");
    return httpd_resp_send(r, (const char *)d, n);
}
// /hoptics and /hoptics/: where the M7 dashboard and Hoptics MT keep their page. Here the page is at /, so send them there
// (a fixed relative address: nothing from the request goes into the reply)
esp_err_t onOldPath(httpd_req_t *r)
{
    httpd_resp_set_status(r, "301 Moved Permanently");
    httpd_resp_set_hdr(r, "Location", "/");
    httpd_resp_set_hdr(r, "Cache-Control", "no-store");
    return httpd_resp_send(r, nullptr, 0);
}

// HTTPS: anything on port 80 goes to the same place on https://
esp_err_t onPlain(httpd_req_t *r)
{
    char host[64] = "", loc[200];
    if (httpd_req_get_hdr_value_str(r, "Host", host, sizeof(host)) != ESP_OK || !host[0] ||
        strspn(host, "abcdefghijklmnopqrstuvwxyzABCDEFGHIJKLMNOPQRSTUVWXYZ0123456789.-:[]") != strlen(host) ||
        !hxparse::localHost(host)) // only to this node's own names: never on to another site
        return httpd_resp_send_err(r, HTTPD_400_BAD_REQUEST, nullptr);
    char *colon = strrchr(host, ':');
    if (colon && !strchr(host, ']'))
        *colon = 0; // the port
    const char *u = r->uri[0] == '/' && !strpbrk(r->uri, "\r\n") ? r->uri : "/";
    snprintf(loc, sizeof(loc), "https://%s%s", host, u);
    httpd_resp_set_status(r, "301 Moved Permanently");
    httpd_resp_set_hdr(r, "Location", loc);
    httpd_resp_set_hdr(r, "Cache-Control", "no-store");
    return httpd_resp_send(r, nullptr, 0);
}

bool startPlain()
{
    httpd_config_t c = HTTPD_DEFAULT_CONFIG();
    c.server_port = 80;
    c.ctrl_port = 32771;
    c.stack_size = 3072;
    c.max_open_sockets = 2;
    c.lru_purge_enable = true;
    c.max_uri_handlers = 1;
    c.uri_match_fn = httpd_uri_match_wildcard;
    c.core_id = tskNO_AFFINITY;
    if (httpd_start(&plain, &c) != ESP_OK) {
        plain = nullptr;
        return false;
    }
    const httpd_uri_t any = {"/*", HTTP_GET, onPlain, nullptr};
    httpd_register_uri_handler(plain, &any);
    return true;
}
} // namespace

bool start(uint16_t port, const char *tlsHost)
{
    if (srv)
        return true;
    makeLocks();
    secure = tlsHost && hxtls::begin(tlsHost);
    if (tlsHost && !secure) {
        hxlog::line("web page: no HTTPS, so it stays off");
        return false;
    }
    httpd_config_t c = HTTPD_DEFAULT_CONFIG();
    c.server_port = secure ? 443 : port;
    if (secure) // every new socket does the TLS handshake first (hx_tls)
        c.open_fn = [](httpd_handle_t h, int fd) -> esp_err_t { return (esp_err_t)hxtls::onOpen(h, fd); };
    c.ctrl_port = 32770;
    c.stack_size = 6144;
    c.max_open_sockets = 7; // a browser opens up to 6 at once; fewer made it drop live requests (page flapping)
    c.lru_purge_enable = true;
    c.max_uri_handlers = 36; // 3 files, 28 API calls, the certificate, 2 old page addresses, and room to spare
    c.recv_wait_timeout = 10; // an update arrives over a slow link sometimes
    c.max_resp_headers = 12;
    c.core_id = secure ? 0 : tskNO_AFFINITY; // HTTPS: handshakes are heavy maths, kept off the core the screen and radio run on
    c.task_priority = tskIDLE_PRIORITY + 3;
    if (httpd_start(&srv, &c) != ESP_OK) {
        srv = nullptr;
        hxlog::line("web page: the server did not start");
        return false;
    }
    for (size_t i = 0; i < sizeof(files) / sizeof(files[0]); i++) {
        httpd_uri_t u = {files[i].path, HTTP_GET, onFile, (void *)(intptr_t)i};
        httpd_register_uri_handler(srv, &u);
    }
    const httpd_uri_t api[] = {{"/api/login", HTTP_POST, onLogin, nullptr},
                               {"/api/logout", HTTP_POST, onLogout, nullptr},
                               {"/api/state", HTTP_GET, onState, nullptr},
                               {"/api/log", HTTP_GET, onLog, nullptr},
                               {"/api/update", HTTP_POST, onUpdate, nullptr},
                               {"/api/tile", HTTP_POST, onTile, nullptr},
                               {"/api/send", HTTP_POST, onSend, nullptr},
                               {"/api/channel", HTTP_POST, onJoin, nullptr},
                               {"/api/settings", HTTP_POST, onSettings, nullptr},
                               {"/api/advert", HTTP_POST, onAdvert, nullptr},
                               {"/api/tiles/clear", HTTP_POST, onTilesClear, nullptr},
                               {"/api/files", HTTP_GET, onFiles, nullptr},
                               {"/api/files/get", HTTP_GET, onFileGet, nullptr},
                               {"/api/files/put", HTTP_POST, onFilePut, nullptr},
                               {"/api/files/mkdir", HTTP_POST, onMkdir, nullptr},
                               {"/api/files/delete", HTTP_POST, onDelete, nullptr},
                               {"/api/backup", HTTP_POST, onBackup, nullptr},
                               {"/api/restore", HTTP_POST, onRestore, nullptr},
                               {"/api/site", HTTP_GET, onSite, nullptr},
                               {"/api/site/run", HTTP_POST, onSiteRun, nullptr},
                               {"/api/remote", HTTP_POST, onRemote, nullptr},
                               {"/api/remote", HTTP_GET, onRemoteState, nullptr},
                               {"/api/reach", HTTP_POST, onReachAsk, nullptr},
                               {"/api/reach", HTTP_GET, onReach, nullptr},
                               {"/api/trace", HTTP_POST, onTrace, nullptr},
                               {"/api/trace", HTTP_GET, onTraceState, nullptr},
                               {"/api/chq", HTTP_GET, onChq, nullptr},
                               {"/api/chq", HTTP_POST, onChqDo, nullptr}};
    for (const auto &u : api)
        httpd_register_uri_handler(srv, &u);
    const httpd_uri_t old[] = {{"/hoptics", HTTP_GET, onOldPath, nullptr}, {"/hoptics/", HTTP_GET, onOldPath, nullptr}};
    for (const auto &u : old)
        httpd_register_uri_handler(srv, &u);
    if (secure) {
        const httpd_uri_t cert = {"/hoptics.crt", HTTP_GET, onCert, nullptr};
        httpd_register_uri_handler(srv, &cert);
        if (!startPlain())
            hxlog::line("web page: port 80 didn't start (type https:// yourself)");
    }
    hxlog::line("web page on, port %u%s", (unsigned)c.server_port, secure ? ", HTTPS" : "");
    return true;
}

void stop()
{
    if (!srv)
        return;
    httpd_stop(srv);
    srv = nullptr;
    if (plain) {
        httpd_stop(plain);
        plain = nullptr;
    }
    hxlog::line("web page off");
}

bool running() { return srv != nullptr; }

void setPin(const char *p)
{
    makeLocks();
    const bool first = !pin[0]; // just started: the sessions kept under this same PIN come back
    bool changed = false;
    xSemaphoreTake(lock, portMAX_DELAY);
    if (strcmp(pin, p)) {
        strncpy(pin, p, sizeof(pin) - 1);
        memset(ses, 0, sizeof(ses)); // a new PIN signs everyone out
        memset(strikes, 0, sizeof(strikes)); // and clears every lock: the owner is never kept out for long
        hourFails = 0;
        allUntil = 0;
        changed = true;
    }
    xSemaphoreGive(lock);
    if (!changed)
        return;
    Preferences nv;
    char toks[4][33] = {};
    uint32_t left[4] = {};
    bool restore = false;
    if (first && nv.begin("hxweb", true)) {
        // sessions saved before the time left was kept have no "sesleft": they are dropped, one sign-in after the update
        restore = nv.getString("sespin", "") == String(p) && nv.getBytes("ses", toks, sizeof(toks)) == sizeof(toks) &&
                  nv.getBytes("sesleft", left, sizeof(left)) == sizeof(left);
        nv.end();
    }
    if (!restore) {
        if (!first)
            keepSessions(); // a new PIN: the kept sessions go too
        return;
    }
    xSemaphoreTake(lock, portMAX_DELAY);
    const uint32_t now = millis();
    for (int i = 0; i < 4; i++)
        if (strspn(toks[i], "0123456789abcdef") == 32 && hxsession::restoredLast(now, left[i], SESSION_MS, ses[i].last)) {
            memcpy(ses[i].tok, toks[i], 32);
            ses[i].tok[32] = 0; // it has the time it had left when saved, not a new 12 hours
            savedLive = true;   // the saved copy is still to be brought up to date (or cleared) by tick()
        }
    xSemaphoreGive(lock);
}

void setFeed(const char *url)
{
    makeLocks();
    // the origin the page's own WebSocket goes to (app.js Feed.connect: no scheme means wss, http(s) becomes ws(s)),
    // and only from plain host characters: a ';' in a typed address must not add to the policy
    char origin[100] = "", host[64], path[64];
    bool tls;
    uint16_t port;
    if (url && url[0] && hxfeed::splitUrl(url, tls, host, sizeof(host), port, path, sizeof(path)) &&
        strspn(host, "abcdefghijklmnopqrstuvwxyzABCDEFGHIJKLMNOPQRSTUVWXYZ0123456789.-") == strlen(host)) {
        if (port == (tls ? 443 : 80))
            snprintf(origin, sizeof(origin), "%s://%s", tls ? "wss" : "ws", host);
        else
            snprintf(origin, sizeof(origin), "%s://%s:%u", tls ? "wss" : "ws", host, (unsigned)port);
    }
    xSemaphoreTake(lock, portMAX_DELAY);
    snprintf(reachServer, sizeof(reachServer), "%s", origin[0] ? url : ""); // Reach asks the same server
    makeCsp(origin);
    xSemaphoreGive(lock);
}

uint8_t sessions()
{
    if (!lock)
        return 0;
    uint8_t n = 0;
    xSemaphoreTake(lock, portMAX_DELAY);
    const uint32_t now = millis();
    for (auto &s : ses)
        n += s.tok[0] && now - s.last < SESSION_MS;
    xSemaphoreGive(lock);
    return n;
}

uint32_t lockedS()
{
    if (!lock)
        return 0;
    xSemaphoreTake(lock, portMAX_DELAY);
    const int32_t left = allUntil ? (int32_t)(allUntil - millis()) : 0;
    xSemaphoreGive(lock);
    return left > 0 ? (uint32_t)left / 1000 + 1 : 0;
}

// main loop: keeps the saved time left of the signed-in browsers current (and clears it once the last one runs out)
void tick()
{
    static uint32_t at = 0;
    const uint32_t now = millis();
    if (!lock || now - at < SNAPSHOT_MS)
        return;
    at = now;
    if (sessions() || savedLive)
        keepSessions();
}

bool take(Query &q)
{
    if (!waiting || !lock) // a plain read first: the main loop asks on every pass
        return false;
    xSemaphoreTake(lock, portMAX_DELAY);
    const bool mine = waiting && !taken;
    if (mine) {
        q = pending;
        taken = true;
    }
    xSemaphoreGive(lock);
    return mine;
}

void answer(std::string &&body)
{
    xSemaphoreTake(lock, portMAX_DELAY);
    if (reply && taken) {
        *reply = std::move(body);
        xSemaphoreGive(ready);
    }
    xSemaphoreGive(lock);
}
} // namespace hxweb

#else // a PC (the screen simulator): no server

namespace hxweb
{
bool start(uint16_t, const char *) { return false; }
void stop() {}
bool running() { return false; }
void setPin(const char *) {}
void setFeed(const char *) {}
uint8_t sessions() { return 0; }
uint32_t lockedS() { return 0; }
void tick() {}
bool take(Query &) { return false; }
void answer(std::string &&) {}
} // namespace hxweb

#endif
