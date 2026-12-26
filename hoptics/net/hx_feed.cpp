// Live feed from a CoreScope server (see hx_feed.h). The JSON is not parsed in full: only the few fields used are
// picked out, and anything that doesn't look right is dropped. The WebSocket client is the minimum the feed needs:
// text messages in, pings answered, nothing else sent.
#include "hx_log.h"
#include "hx_feed.h"
#include "hx_region.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>

namespace hxfeed
{

namespace
{
int hexVal(char c)
{
    if (c >= '0' && c <= '9')
        return c - '0';
    if (c >= 'a' && c <= 'f')
        return c - 'a' + 10;
    if (c >= 'A' && c <= 'F')
        return c - 'A' + 10;
    return -1;
}

// the text after "key": (skipping whitespace), or nullptr
const char *field(const char *s, const char *end, const char *key)
{
    size_t kn = strlen(key);
    for (const char *p = s; p + kn + 3 <= end; p++) {
        if (*p != '"' || memcmp(p + 1, key, kn) != 0 || p[kn + 1] != '"')
            continue;
        const char *q = p + kn + 2;
        while (q < end && (*q == ' ' || *q == ':' || *q == '\t' || *q == '\r' || *q == '\n'))
            q++;
        return q < end ? q : nullptr;
    }
    return nullptr;
}

// a JSON string value into out (escapes kept simple: \x -> x, \uXXXX -> '?'); false, with out left empty, when it is
// not a string or the message ends before its closing quote
bool str(const char *v, const char *end, char *out, size_t n)
{
    out[0] = 0;
    if (!v || *v != '"')
        return false;
    size_t o = 0;
    for (const char *p = v + 1; p < end; p++) {
        char c = *p;
        if (c == '"') {
            out[o] = 0;
            return true;
        }
        if (c == '\\' && p + 1 < end) {
            c = *++p;
            if (c == 'u') {
                if (end - p <= 4)
                    break;
                p += 4;
                c = '?';
            }
        }
        if (o + 1 < n)
            out[o++] = c;
    }
    out[0] = 0;
    return false;
}

// a JSON number into SNR * 4, held to what an int8_t can carry. The number is copied out first: the message is not
// terminated, so strtod on it could read past the end.
int8_t snr4(const char *v, const char *end)
{
    char num[24];
    size_t k = 0;
    while (v + k < end && k + 1 < sizeof(num) && v[k] && strchr("0123456789+-.eE", v[k]))
        num[k] = v[k], k++;
    num[k] = 0;
    double s = strtod(num, nullptr) * 4;
    return s >= 127 ? 127 : s <= -128 ? -128 : (int8_t)s;
}
} // namespace

bool parse(const char *json, size_t n, Item &out)
{
    const char *end = json + n;
    const char *v = field(json, end, "raw_hex");
    if (!v || *v != '"')
        return false;
    out.len = 0;
    for (const char *p = v + 1; p + 1 < end && *p != '"'; p += 2) {
        int a = hexVal(p[0]), b = hexVal(p[1]);
        if (a < 0 || b < 0 || out.len == sizeof(out.raw))
            return false;
        out.raw[out.len++] = (uint8_t)(a << 4 | b);
    }
    if (out.len < 2)
        return false;
    memset(out.obsKey, 0, sizeof(out.obsKey));
    char id[16];
    if (str(field(json, end, "observer_id"), end, id, sizeof(id)) && strlen(id) >= 12) {
        uint8_t key[6];
        bool hex = true;
        for (int i = 0; i < 6 && hex; i++) {
            int a = hexVal(id[2 * i]), b = hexVal(id[2 * i + 1]);
            hex = a >= 0 && b >= 0;
            if (hex)
                key[i] = (uint8_t)(a << 4 | b);
        }
        if (hex) // a key with a non-hex digit stays all zero, as if the message had none
            memcpy(out.obsKey, key, sizeof(key));
    }
    str(field(json, end, "observer_name"), end, out.obsName, sizeof(out.obsName)); // empty unless a whole string
    v = field(json, end, "snr");
    out.snr4 = (v && *v != 'n') ? snr4(v, end) : 0;
    return true;
}

bool splitUrl(const char *url, bool &tls, char *host, size_t hostN, uint16_t &port, char *path, size_t pathN)
{
    while (*url == ' ')
        url++;
    tls = true;
    if (!strncasecmp(url, "wss://", 6) || !strncasecmp(url, "https://", 8)) // schemes are case-insensitive
        url = strchr(url, '/') + 2;
    else if (!strncasecmp(url, "ws://", 5) || !strncasecmp(url, "http://", 7)) {
        url = strchr(url, '/') + 2;
        tls = false;
    }
    size_t h = strcspn(url, ":/ ");
    if (!h || h >= hostN)
        return false;
    memcpy(host, url, h);
    host[h] = 0;
    url += h;
    port = tls ? 443 : 80;
    if (*url == ':') {
        long p = strtol(url + 1, (char **)&url, 10);
        if (p <= 0 || p > 65535)
            return false;
        port = (uint16_t)p;
    }
    if (*url != '/')
        url = "/ws"; // CoreScope's live feed
    size_t pn = strcspn(url, " ");
    if (pn >= pathN)
        return false;
    memcpy(path, url, pn);
    path[pn] = 0;
    return true;
}

bool listPath(const char *ws, char *out, size_t n)
{
    const size_t w = strlen(ws), base = w >= 3 && !strcmp(ws + w - 3, "/ws") ? w - 3 : 0;
    const int k = snprintf(out, n, "%.*s/api/observers", (int)base, ws);
    return k > 0 && (size_t)k < n;
}

} // namespace hxfeed

#if defined(ARDUINO_ARCH_ESP32)
#include "hx_feed_roots.h"
#include <WiFi.h>
#include <WiFiClientSecure.h>
#include <esp_heap_caps.h>
#include <esp_system.h>
#include <freertos/FreeRTOS.h>
#include <freertos/semphr.h>
#include <freertos/task.h>
#include <new>

namespace hxfeed
{
namespace
{
constexpr int RING = 16;           // packets waiting for the main loop
constexpr size_t MSG_MAX = 12288;  // a feed message is a few KB; bigger ones are skipped
constexpr uint32_t SILENT_MS = 75000; // the server pings every 30 s: this long without a byte means the link is gone

SemaphoreHandle_t lock = nullptr;
Item *ring = nullptr;
int head = 0, count = 0;
char url[96] = "", ua[48] = "HopticsMC";
char region[hxregion::TEXT_MAX] = ""; // "" for all of them
constexpr uint32_t LIST_MS = 3 * 3600 * 1000; // how long an observer list is good for
constexpr size_t LIST_MAX = 1024 * 1024;      // bytes; a bigger list is refused
uint8_t (*obs)[hxregion::KEY_LEN] = nullptr;      // the region's observers: written by the task, under the lock
int nObs = 0;
bool listOk = false; // obs is for this server and region
uint32_t listAt = 0;
volatile bool want = false;
volatile uint32_t gen = 0; // bumps on every start()/stop(): the task drops its connection and starts over
volatile State st = State::OFF;
volatile uint32_t nPackets = 0;
char err[64] = "";
char moved[96] = ""; // where the server said it moved to (followed for this session)
const char *dropWhy = ""; // why the last connection ended (for the USB log)
int dropCode = 0;          // and the error code under it, when there is one
volatile uint32_t busy = 0; // microseconds spent reading, decrypting and picking packets out (not waiting)

// Reach's lookups (ask/take): asked for by the main loop or the web server, run by the task
constexpr size_t LOOK_MAX = 256 * 1024;       // the longest reply taken (a big server's observer list is ~110 KB)
constexpr uint32_t LOOK_MS = 70000;           // a whole lookup: a busy server can take most of a minute to add one up
constexpr uint32_t LOOK_KEEP_MS = 60000;      // a reply nobody fetched
constexpr uint32_t LOOK_QUIET_MS = 15000;     // after the last lookup, before the feed takes the connection back
struct Look {
    enum : uint8_t { IDLE, QUEUED, BUSY, DONE, FAILED } state = IDLE;
    uint32_t id = 0, at = 0;
    char path[480] = "";
    char err[64] = "";
    char *body = nullptr;
    size_t len = 0;
};
Look *looks = nullptr;          // two (Who), made with the first lookup
volatile bool lookWaiting = false; // one is queued: the feed's connection steps aside
uint32_t lookIds = 0;
uint32_t lookEnd = 0;           // the task only: when the lookup being run has to be over (0: none is)

// adds the time from here to the end of the scope to busy
struct Busy {
    uint32_t t = micros();
    ~Busy() { busy += micros() - t; }
};
bool relist = false;       // the last session ended only to read the observer list again
bool memWait = false;      // the last try waited for memory: try again soon, without backing off
bool taskUp = false;       // the feed's task is running (start() and pop() only: the main loop)
uint32_t upTried = 0;      // when bringUp() last ran
const char *const NO_MEMORY = "Not enough memory for the feed";

// a buffer from PSRAM when the board has it, else from internal RAM; nullptr when neither has room
void *bigAlloc(size_t n)
{
    void *p = heap_caps_malloc(n, MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
    return p ? p : malloc(n);
}

void setErr(const char *e)
{
    xSemaphoreTake(lock, portMAX_DELAY);
    strncpy(err, e, sizeof(err) - 1);
    err[sizeof(err) - 1] = 0;
    xSemaphoreGive(lock);
}

void push(const Item &it)
{
    xSemaphoreTake(lock, portMAX_DELAY);
    if (!ring) { // nowhere to keep it
        xSemaphoreGive(lock);
        return;
    }
    if (count == RING) { // the main loop is behind: the oldest goes
        head = (head + 1) % RING;
        count--;
    }
    ring[(head + count) % RING] = it;
    count++;
    xSemaphoreGive(lock);
    nPackets++;
}

// read exactly n bytes, or give up (timeout, closed, or asked to stop)
bool readN(Client &c, uint8_t *p, size_t n, uint32_t gen0)
{
    Busy b;
    uint32_t t0 = millis();
    while (n) {
        if (gen != gen0)
            return false;
        if (lookEnd ? (int32_t)(millis() - lookEnd) >= 0 : lookWaiting) {
            dropWhy = lookEnd ? "too slow" : "a lookup";
            return false;
        }
        if (!c.connected()) {
            dropWhy = "the connection closed";
            return false;
        }
        int a = c.available();
        if (a < 0) { // the secure client's read failed: a is mbedTLS's error code
            dropCode = a;
            dropWhy = "a read failed";
            return false;
        }
        if (a == 0) {
            if (millis() - t0 > SILENT_MS) {
                dropWhy = "nothing heard for 75 s";
                return false;
            }
            busy += micros() - b.t; // the wait isn't work
            vTaskDelay(pdMS_TO_TICKS(20));
            b.t = micros();
            continue;
        }
        int got = c.read(p, n < (size_t)a ? n : (size_t)a);
        if (got <= 0) {
            dropWhy = "a read failed";
            return false;
        }
        p += got, n -= got;
        t0 = millis();
    }
    return true;
}

// a client frame (clients must mask what they send)
void sendFrame(Client &c, uint8_t op, const uint8_t *data, size_t n)
{
    uint8_t f[6 + 125];
    if (n > 125)
        n = 125;
    uint32_t mask = esp_random();
    f[0] = 0x80 | op;
    f[1] = 0x80 | (uint8_t)n;
    memcpy(f + 2, &mask, 4);
    for (size_t i = 0; i < n; i++)
        f[6 + i] = data[i] ^ f[2 + (i & 3)];
    c.write(f, 6 + n);
}

void base64(const uint8_t *in, int n, char *out)
{
    static const char *t = "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789+/";
    int o = 0;
    for (int i = 0; i < n; i += 3) {
        uint32_t v = in[i] << 16 | (i + 1 < n ? in[i + 1] << 8 : 0) | (i + 2 < n ? in[i + 2] : 0);
        out[o++] = t[v >> 18 & 63];
        out[o++] = t[v >> 12 & 63];
        out[o++] = i + 1 < n ? t[v >> 6 & 63] : '=';
        out[o++] = i + 2 < n ? t[v & 63] : '=';
    }
    out[o] = 0;
}

struct Answer {
    bool chunked = false, packed = false;
    bool keep = false; // the server leaves the connection open after this
    int code = 0;
    long len = -1; // Content-Length, -1 when not given
};

// A lookup's connection, kept for the next one: opening a secure one takes seconds. It stands in for the feed's, which
// waits meanwhile, and goes before the feed comes back. The feed's task only.
struct Kept {
    Client *c = nullptr;
    char host[64] = ""; // what it was opened to
    uint16_t port = 0;
    bool tls = false;
    uint32_t gen = 0;
} kept;

void dropKept()
{
    if (!kept.c)
        return;
    kept.c->stop();
    delete kept.c;
    kept.c = nullptr;
}

// connects, asks, and reads the answer's headers. list: a plain GET, of the observer list or of look (a path from
// "/api/" on, next to the feed), else the feed itself. nullptr when that didn't work (err and st say why; a redirect
// it can take is left in moved)
Client *request(uint32_t gen0, bool list, Answer &ans, const char *look = nullptr)
{
    char u[96], host[64], path[64];
    xSemaphoreTake(lock, portMAX_DELAY);
    strcpy(u, moved[0] ? moved : url);
    xSemaphoreGive(lock);
    bool tls;
    uint16_t port;
    static char ask[80 + sizeof(Look::path)], req[sizeof(ask) + 320]; // the task's own scratch: too big for its stack
    if (!splitUrl(u, tls, host, sizeof(host), port, path, sizeof(path)) || !listPath(path, ask, sizeof(ask))) {
        setErr("Server address not understood");
        st = State::FAILED;
        return nullptr;
    }
    if (look) // in the list's place: "<base>/api/observers" -> "<base>/api/..."
        snprintf(ask + strlen(ask) - strlen("/api/observers"), sizeof(Look::path), "%s", look);
    char wsPath[sizeof(path)];
    strcpy(wsPath, path);
    if (!look || kept.gen != gen0 || kept.port != port || kept.tls != tls || strcmp(kept.host, host) || (kept.c && !kept.c->connected()))
        dropKept();
    Client *c = kept.c;
    kept.c = nullptr;
    bool again = c != nullptr;
retry:
    if (!c && heap_caps_get_free_size(MALLOC_CAP_INTERNAL) < 10 * 1024) { // Bluetooth and Wi-Fi come first
        setErr("Waiting for free memory");
        st = State::FAILED;
        memWait = true;
        return nullptr;
    }
    // the clients live on the heap: a TLS client is too big for this task's stack
    const bool fresh = !c;
    if (fresh)
        c = tls ? (Client *)new WiFiClientSecure() : (Client *)new WiFiClient();
    if (fresh && tls) {
        static_cast<WiFiClientSecure *>(c)->setCACert(HOPTICS_FEED_ROOTS);
        static_cast<WiFiClientSecure *>(c)->setHandshakeTimeout(15);
    }
    st = State::CONNECTING;
    dropCode = 0;
    if (fresh && !c->connect(host, port)) {
        char e[64] = "Couldn't reach the server", m[48];
        if (tls && static_cast<WiFiClientSecure *>(c)->lastError(m, sizeof(m)) != 0) // mbedTLS says why (a certificate it doesn't trust...)
            snprintf(e, sizeof(e), "Secure link failed: %.40s", m);
        setErr(e);
        st = State::FAILED;
        delete c;
        return nullptr;
    }
    if (look) {
        strcpy(kept.host, host);
        kept.port = port, kept.tls = tls, kept.gen = gen0;
    }
    uint8_t key[16];
    char key64[28];
    esp_fill_random(key, sizeof(key));
    base64(key, sizeof(key), key64);
    int n = list ? snprintf(req, sizeof(req),
                            "GET %s HTTP/1.1\r\nHost: %s\r\nAccept: application/json\r\nAccept-Encoding: identity\r\n"
                            "Connection: %s\r\nUser-Agent: %s\r\n\r\n",
                            ask, host, look ? "keep-alive" : "close", ua)
                 : snprintf(req, sizeof(req),
                     "GET %s HTTP/1.1\r\nHost: %s\r\nUpgrade: websocket\r\nConnection: Upgrade\r\nSec-WebSocket-Key: %s\r\n"
                     "Sec-WebSocket-Version: 13\r\nUser-Agent: %s\r\n\r\n",
                     path, host, key64, ua);
    c->write((const uint8_t *)req, n);
    // the answer's headers, up to the blank line; the first must be "HTTP/1.1 101" (switching to WebSocket), or 200 for the list
    char line[128];
    int ln = 0, lines = 0, code = 0;
    const char *noMove = nullptr; // why a redirect wasn't taken, when one wasn't
    bool took = false;            // a redirect was taken (with two Location lines, one may be taken and one not)
    for (;;) {
        uint8_t b;
        if (!readN(*c, &b, 1, gen0)) {
            if (again && !lines && !ln && gen == gen0) { // the server had let the kept one go: once more, on a new one
                again = false;
                c->stop();
                delete c;
                c = nullptr;
                goto retry;
            }
            setErr("No answer from the server");
            st = State::FAILED;
            c->stop();
            delete c;
            return nullptr;
        }
        if (b == '\r')
            continue;
        if (b != '\n') {
            if (ln < (int)sizeof(line) - 1) // long header lines are cut short; only the first one is read
                line[ln++] = (char)b;
            continue;
        }
        line[ln] = 0;
        if (lines++ == 0) {
            code = atoi(line + (ln > 9 ? 9 : ln));
            ans.keep = !strncmp(line, "HTTP/1.1 ", 9);
        }
        else if (code >= 301 && code <= 308 && !strncasecmp(line, "Location:", 9)) {
            const char *v = line + 9;
            while (*v == ' ')
                v++;
            // follow only an address that fits and reads, and never from a secure link to a plain one: the server
            // (or anyone on the path, if it's plain) shouldn't be able to switch encryption off.
            // host and path are done with (the request went out): they hold the new address's parts
            bool tls2;
            uint16_t port2;
            if (strlen(v) >= sizeof(moved) || !splitUrl(v, tls2, host, sizeof(host), port2, path, sizeof(path)))
                noMove = "Server moved to an address it can't use";
            else if (tls && !tls2)
                noMove = "Server moved to an insecure address";
            else {
                char to[sizeof(moved)];
                // the list's new address isn't the feed's: keep the server it names, with the feed's own path
                const int k = list ? snprintf(to, sizeof(to), "%s://%s:%u%s", tls2 ? "wss" : "ws", host, (unsigned)port2, wsPath)
                                   : snprintf(to, sizeof(to), "%s", v);
                if (k < 0 || k >= (int)sizeof(to))
                    noMove = "Server moved to an address it can't use";
                else {
                    xSemaphoreTake(lock, portMAX_DELAY);
                    if (gen == gen0) // not if start() has set a new address meanwhile
                        strcpy(moved, to); // the task tries there next
                    xSemaphoreGive(lock);
                    took = true;
                }
            }
        } else if (!strncasecmp(line, "Content-Length:", 15))
            ans.len = strtol(line + 15, nullptr, 10);
        else if (!strncasecmp(line, "Connection:", 11))
            ans.keep = ans.keep && !strcasestr(line + 11, "close");
        else if (!strncasecmp(line, "Transfer-Encoding:", 18))
            ans.chunked = true;
        else if (!strncasecmp(line, "Content-Encoding:", 17))
            ans.packed = !strcasestr(line + 17, "identity");
        if (!ln)
            break; // end of the headers
        ln = 0;
    }
    ans.code = code;
    if (code != (list ? 200 : 101)) {
        char e[64];
        snprintf(e, sizeof(e), "Server said: %d", code);
        setErr(noMove && !took ? noMove : e);
        st = State::FAILED;
        c->stop();
        delete c;
        return nullptr;
    }
    return c;
}

// the bytes of the list's answer into the scanner. False: cut off, too big, or not a list
bool readList(Client &c, uint32_t gen0, const Answer &ans, hxregion::Scan &scan)
{
    uint8_t b[256];
    size_t total = 0;
    if (ans.packed || (!ans.chunked && ans.len > (long)LIST_MAX))
        return false;
    if (!ans.chunked) {
        // no length given: a byte at a time, as there is no telling how many more will come
        while (!scan.done()) {
            size_t k = 1;
            if (ans.len >= 0) {
                k = (size_t)ans.len - total;
                k = k < sizeof(b) ? k : sizeof(b);
            }
            if (!k || total + k > LIST_MAX || !readN(c, b, k, gen0))
                return false;
            total += k;
            for (size_t i = 0; i < k; i++)
                if (!scan.feed((char)b[i]))
                    return false;
        }
        return true;
    }
    while (!scan.done()) { // chunks: a line with the size in hex, the bytes, an empty line
        size_t len = 0;
        int digits = 0;
        bool ext = false; // past the size: anything up to the end of the line is skipped
        for (int i = 0;; i++) {
            uint8_t ch;
            if (i > 128 || !readN(c, &ch, 1, gen0))
                return false;
            if (ch == '\n')
                break;
            const int h = ext ? -1 : hxregion::hexVal((char)ch);
            if (h < 0)
                ext = true;
            else if (++digits > 6)
                return false;
            else
                len = len << 4 | (size_t)h;
        }
        if (!digits || !len || total + len > LIST_MAX) // the last chunk (0) before the list closed: cut off
            return false;
        total += len;
        while (len) {
            const size_t k = len < sizeof(b) ? len : sizeof(b);
            if (!readN(c, b, k, gen0))
                return false;
            for (size_t i = 0; i < k; i++)
                if (!scan.feed((char)b[i]))
                    return false;
            len -= k;
        }
        if (!readN(c, b, 2, gen0) || b[0] != '\r' || b[1] != '\n')
            return false;
    }
    return true;
}

// the region's observers, from the server's list. scratch: at least MAX_KEYS keys. False: err and st say why
bool fetchList(uint32_t gen0, uint8_t *scratch)
{
    char want1[sizeof(region)];
    xSemaphoreTake(lock, portMAX_DELAY);
    strcpy(want1, region);
    xSemaphoreGive(lock);
    Answer ans;
    Client *c = request(gen0, true, ans);
    if (!c)
        return false;
    uint8_t(*keys)[hxregion::KEY_LEN] = (uint8_t(*)[hxregion::KEY_LEN])scratch;
    hxregion::Scan scan(want1, keys, hxregion::MAX_KEYS);
    const bool ok = readList(*c, gen0, ans, scan);
    c->stop();
    delete c;
    if (ok && scan.count()) {
        xSemaphoreTake(lock, portMAX_DELAY);
        if (gen == gen0) { // not when the server or the region changed meanwhile
            memcpy(obs, keys, (size_t)scan.count() * hxregion::KEY_LEN);
            nObs = scan.count();
            listOk = true;
            listAt = millis();
        }
        xSemaphoreGive(lock);
        hxlog::line("feed region: %d observers", scan.count());
        return true;
    }
    if (ok) {
        char e[64];
        snprintf(e, sizeof(e), "No observers in %s on this server", want1);
        setErr(e);
    } else
        setErr("Couldn't read the server's observer list");
    st = State::FAILED;
    return false;
}

// may this observer's packets through? (the task only: nobody else changes obs while it runs)
bool picked(const uint8_t key[hxregion::KEY_LEN])
{
    for (int i = 0; i < nObs; i++)
        if (!memcmp(obs[i], key, hxregion::KEY_LEN))
            return true;
    return false;
}

// one connection, from the handshake until it drops or the settings change
void session(uint32_t gen0, uint8_t *msg)
{
    xSemaphoreTake(lock, portMAX_DELAY);
    const bool some = region[0] != 0, fresh = listOk && millis() - listAt < LIST_MS;
    xSemaphoreGive(lock);
    // the list first, on a connection of its own that is closed again: there isn't room for two secure ones
    if (some && !fresh && !fetchList(gen0, msg))
        return; // nothing is shown rather than every region
    Answer ans;
    Client *c = request(gen0, false, ans);
    if (!c)
        return;
    setErr("");
    st = State::LIVE;
    hxlog::line("feed live, stack left %u, internal heap %u", (unsigned)uxTaskGetStackHighWaterMark(nullptr), // no address in the log
                  (unsigned)heap_caps_get_free_size(MALLOC_CAP_INTERNAL));
    size_t have = 0;
    bool skip = false; // the message being read is too big: drop it
    while (gen == gen0 && want) {
        if (some && !have && millis() - listAt >= LIST_MS) { // observers come and go: read the list again
            relist = true;
            break;
        }
        uint8_t h[2];
        if (!readN(*c, h, 2, gen0))
            break;
        uint8_t op = h[0] & 0x0F;
        bool fin = h[0] & 0x80;
        uint64_t len = h[1] & 0x7F;
        if (len == 126 || len == 127) {
            uint8_t e[8];
            int k = len == 126 ? 2 : 8;
            if (!readN(*c, e, k, gen0))
                break;
            len = 0;
            for (int i = 0; i < k; i++)
                len = len << 8 | e[i];
            if (len >> 63) { // the top bit must be 0 (RFC 6455 5.2)
                dropWhy = "the server sent a bad frame";
                break;
            }
        }
        uint8_t mk[4] = {0, 0, 0, 0};
        if ((h[1] & 0x80) && !readN(*c, mk, 4, gen0))
            break;
        if (op >= 8) { // control frame: at most 125 bytes
            uint8_t pl[125];
            if (len > 125 || !readN(*c, pl, (size_t)len, gen0))
                break;
            if (op == 8) { // the server is closing
                dropWhy = "the server closed it";
                break;
            }
            if (op == 9)
                sendFrame(*c, 0x0A, pl, (size_t)len); // ping -> pong
            continue;
        }
        if (op == 1 || op == 2) // a new message starts (0 continues the last one)
            have = 0, skip = false;
        if (skip || len > MSG_MAX - have) { // have <= MSG_MAX, so this can't wrap the way have + len can
            skip = true;
            uint8_t sink[256];
            while (len) { // read it to keep in step, without keeping it
                size_t k = len < sizeof(sink) ? (size_t)len : sizeof(sink);
                if (!readN(*c, sink, k, gen0))
                    break;
                len -= k;
            }
            if (len)
                break;
            continue;
        }
        if (!readN(*c, msg + have, (size_t)len, gen0))
            break;
        have += (size_t)len;
        if (fin && !skip) {
            static Item it; // the task's own scratch (one task)
            Busy b;
            if (parse((const char *)msg, have, it) && (!some || picked(it.obsKey)))
                push(it);
            have = 0;
        }
    }
    c->stop();
    delete c;
    if (gen == gen0 && want && !relist && !lookWaiting) {
        char code[24] = "";
        if (dropCode)
            snprintf(code, sizeof(code), ", error -0x%04x", (unsigned)-dropCode);
        hxlog::line("feed dropped (%s%s), stack left %u, internal heap %u", dropWhy, code, (unsigned)uxTaskGetStackHighWaterMark(nullptr),
                    (unsigned)heap_caps_get_free_size(MALLOC_CAP_INTERNAL));
        setErr("Connection dropped");
        st = State::FAILED;
    }
}

// adds a lookup's reply to its buffer (PSRAM only), which grows as needed; false: no room, or too much of it
struct Body {
    char *b = nullptr;
    size_t n = 0, cap = 0;
    const char *why = "";
    Body() {}
    Body(const Body &) = delete; // it owns b
    Body &operator=(const Body &) = delete;
    ~Body() { free(b); }
    bool add(const uint8_t *p, size_t k)
    {
        if (k > LOOK_MAX - n) {
            why = "The reply is too large";
            return false;
        }
        if (n + k + 1 > cap) {
            size_t want = cap ? cap * 2 : 16 * 1024;
            while (want < n + k + 1)
                want *= 2;
            char *g = (char *)heap_caps_realloc(b, want, MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
            if (!g) {
                why = "Not enough memory";
                return false;
            }
            b = g, cap = want;
        }
        memcpy(b + n, p, k);
        n += k;
        b[n] = 0;
        return true;
    }
};

// the whole of a lookup's reply. False: why in out.why, or cut off
bool readBody(Client &c, uint32_t gen0, Answer &ans, Body &out)
{
    static uint8_t b[1024]; // the task's own scratch
    if (ans.packed)
        return false;
    if (!ans.chunked) {
        if (ans.len > (long)LOOK_MAX) {
            out.why = "The reply is too large";
            return false;
        }
        ans.keep = ans.keep && ans.len >= 0; // without a length only the close ends it
        while (ans.len < 0 || out.n < (size_t)ans.len) {
            size_t k = 1; // no length given: a byte at a time until the server closes
            if (ans.len >= 0) {
                k = (size_t)ans.len - out.n;
                k = k < sizeof(b) ? k : sizeof(b);
            }
            if (!readN(c, b, k, gen0))
                return ans.len < 0 && out.n && gen == gen0 && !c.connected();
            if (!out.add(b, k))
                return false;
        }
        return out.n > 0;
    }
    for (;;) { // chunks: a line with the size in hex, the bytes, an empty line; a size of 0 ends it
        size_t len = 0;
        int digits = 0;
        bool ext = false;
        for (int i = 0;; i++) {
            uint8_t ch;
            if (i > 128 || !readN(c, &ch, 1, gen0))
                return false;
            if (ch == '\n')
                break;
            const int h = ext ? -1 : hexVal((char)ch);
            if (h < 0)
                ext = true;
            else if (++digits > 6)
                return false;
            else
                len = len << 4 | (size_t)h;
        }
        if (!digits)
            return false;
        if (!len) { // and an empty line, unless there are trailers: then the connection isn't used again
            ans.keep = ans.keep && out.n && readN(c, b, 2, gen0) && b[0] == '\r' && b[1] == '\n';
            return out.n > 0;
        }
        while (len) {
            const size_t k = len < sizeof(b) ? len : sizeof(b);
            if (!readN(c, b, k, gen0) || !out.add(b, k))
                return false;
            len -= k;
        }
        if (!readN(c, b, 2, gen0) || b[0] != '\r' || b[1] != '\n')
            return false;
    }
}

// runs a waiting lookup. False: there was none
bool lookup()
{
    char path[sizeof(Look::path)], why[sizeof(Look::err)] = "", err0[sizeof(err)];
    Look *l = nullptr;
    xSemaphoreTake(lock, portMAX_DELAY);
    for (int i = 0; looks && i < 2; i++) {
        Look &k = looks[i];
        if ((k.state == Look::DONE || k.state == Look::FAILED) && millis() - k.at > LOOK_KEEP_MS) { // nobody came for it
            free(k.body);
            k.body = nullptr;
            k.state = Look::IDLE;
        }
        if (k.state == Look::QUEUED && (!l || (int32_t)(k.at - l->at) < 0))
            l = &k;
    }
    if (l) {
        l->state = Look::BUSY;
        strcpy(path, l->path);
    }
    lookWaiting = false;
    for (int i = 0; looks && i < 2; i++)
        lookWaiting = lookWaiting || looks[i].state == Look::QUEUED;
    strcpy(err0, err); // the feed's own state is put back afterwards
    xSemaphoreGive(lock);
    if (!l)
        return false;
    const State st0 = st;
    const uint32_t gen0 = gen;
    Body body;
    bool ok = false;
    if (WiFi.status() != WL_CONNECTED)
        snprintf(why, sizeof(why), "No Wi-Fi");
    else {
        lookEnd = millis() + LOOK_MS;
        if (!lookEnd)
            lookEnd = 1;
        Answer ans;
        const bool wasMoved = moved[0] != 0, held = kept.c != nullptr;
        const uint32_t t0 = millis();
        Client *c = request(gen0, true, ans, path);
        const uint32_t t1 = millis();
        if (!c && moved[0] && !wasMoved && gen == gen0) // the server moved: follow it once
            c = request(gen0, true, ans = Answer(), path);
        if (c) {
            ok = readBody(*c, gen0, ans, body);
            kept.c = c;
            if (!ok || !ans.keep || c->available() > 0 || heap_caps_get_free_size(MALLOC_CAP_INTERNAL) < 10 * 1024)
                dropKept();
            if (!ok)
                snprintf(why, sizeof(why), "%s", body.why[0] ? body.why : "The reply was cut off");
        } else if (ans.code == 404)
            snprintf(why, sizeof(why), "not found"); // the page and the screens know this one
        else if (ans.code == 429 || ans.code == 503)
            snprintf(why, sizeof(why), "The server is busy");
        else {
            xSemaphoreTake(lock, portMAX_DELAY);
            snprintf(why, sizeof(why), "%s", err[0] ? err : "No answer from the server");
            xSemaphoreGive(lock);
        }
        hxlog::line("lookup: %s link, %u ms to its reply, %u ms to read it, %u bytes, %s, internal heap %u", held ? "kept" : "new", // no address in the log
                    (unsigned)(t1 - t0), (unsigned)(millis() - t1), (unsigned)body.n, kept.c ? "stays open" : "closed", (unsigned)heap_caps_get_free_size(MALLOC_CAP_INTERNAL));
        lookEnd = 0;
    }
    xSemaphoreTake(lock, portMAX_DELAY);
    strcpy(err, err0);
    l->at = millis();
    l->state = ok ? Look::DONE : Look::FAILED;
    snprintf(l->err, sizeof(l->err), "%s", why);
    if (ok) {
        l->body = body.b, l->len = body.n;
        body.b = nullptr;
    }
    xSemaphoreGive(lock);
    st = st0 == State::LIVE ? State::CONNECTING : st0;
    return true;
}

void task(void *)
{
    uint8_t *msg = nullptr; // one message as it arrives
    uint32_t backoff = 5000;
    for (;;) {
        static bool quiet = true; // no lookup lately
        static uint32_t lookAt = 0;
        if (lookup()) {
            quiet = false;
            lookAt = millis();
            continue;
        }
        if (!quiet && millis() - lookAt >= LOOK_QUIET_MS) {
            quiet = true;
            dropKept();
        }
        if (!want || !quiet) {
            if (!want)
                st = State::OFF;
            vTaskDelay(pdMS_TO_TICKS(quiet ? 500 : 50));
            continue;
        }
        if (!msg)
            msg = (uint8_t *)bigAlloc(MSG_MAX);
        if (!ring) {
            Item *r = (Item *)bigAlloc(sizeof(Item) * RING);
            xSemaphoreTake(lock, portMAX_DELAY);
            ring = r;
            xSemaphoreGive(lock);
        }
        if (!obs) {
            uint8_t(*o)[hxregion::KEY_LEN] = (uint8_t(*)[hxregion::KEY_LEN])bigAlloc(hxregion::MAX_KEYS * hxregion::KEY_LEN);
            xSemaphoreTake(lock, portMAX_DELAY);
            obs = o;
            xSemaphoreGive(lock);
        }
        if (!msg || !ring || !obs) { // stay off and say why; try again in 30 s
            setErr(NO_MEMORY);
            st = State::FAILED;
            const uint32_t gen0 = gen;
            for (int i = 0; i < 120 && gen == gen0 && want && !lookWaiting; i++)
                vTaskDelay(pdMS_TO_TICKS(250));
            continue;
        }
        if (WiFi.status() != WL_CONNECTED) {
            st = State::NO_WIFI;
            vTaskDelay(pdMS_TO_TICKS(1000));
            continue;
        }
        uint32_t gen0 = gen;
        uint32_t t0 = millis();
        const bool wasMoved = moved[0] != 0;
        memWait = relist = false;
        session(gen0, msg);
        if (gen != gen0 || !want || relist || lookWaiting)
            continue; // settings changed, the list is due, or a lookup waits: go again right away
        if (moved[0] && !wasMoved)
            continue; // the server moved: follow it once, right away
        if (memWait) {
            for (int i = 0; i < 120 && gen == gen0 && want && !lookWaiting; i++)
                vTaskDelay(pdMS_TO_TICKS(250));
            continue;
        }
        if (millis() - t0 > 60000)
            backoff = 5000; // it was up for a while: start the wait over
        uint32_t until = millis() + backoff;
        while ((int32_t)(until - millis()) > 0 && gen == gen0 && want && !lookWaiting)
            vTaskDelay(pdMS_TO_TICKS(250));
        backoff = backoff < 300000 ? backoff * 2 : 300000; // 5 s, 10 s ... 5 min
    }
}

// the lock and the task, made once; while there is no memory for them the feed stays off with the reason
// (pop() tries again every 30 s). The task allocates its own buffers, so it can wait for memory itself.
void bringUp()
{
    upTried = millis();
    if (!lock)
        lock = xSemaphoreCreateMutex();
    if (!lock) { // no task can be running yet, so err is safe to write here
        snprintf(err, sizeof(err), "%s", NO_MEMORY);
        st = State::FAILED;
        return;
    }
    if (!taskUp) // TLS needs a deep stack (8 KB left only ~2 KB spare on device logs); it stays in internal RAM
        taskUp = xTaskCreatePinnedToCore(task, "hoptics-feed", 10 * 1024, nullptr, 1, nullptr, tskNO_AFFINITY) == pdPASS;
    if (!taskUp) {
        setErr(NO_MEMORY);
        st = State::FAILED;
    }
}
} // namespace

void start(const char *u, const char *userAgent, const char *r)
{
    if (!taskUp)
        bringUp();
    if (lock) // without one there is no task yet to share these with
        xSemaphoreTake(lock, portMAX_DELAY);
    char clean[hxregion::TEXT_MAX];
    if (!hxregion::clean(r, clean)) // never taken as "every region": 000 is no airport, so nothing gets through
        strcpy(clean, "000");
    if (strcmp(url, u) || strcmp(region, clean))
        listOk = false, nObs = 0;
    strcpy(region, clean);
    strncpy(url, u, sizeof(url) - 1);
    strncpy(ua, userAgent, sizeof(ua) - 1);
    moved[0] = 0;
    count = 0;
    gen++; // under the lock, so a session for the old address can't write moved after it's cleared
    if (lock)
        xSemaphoreGive(lock);
    nPackets = 0;
    want = true;
}

void stop()
{
    want = false;
    gen++;
}

bool pop(Item &out)
{
    if (want && !taskUp && millis() - upTried >= 30000)
        bringUp();
    if (!lock)
        return false;
    xSemaphoreTake(lock, portMAX_DELAY);
    bool got = ring && count > 0;
    if (got) {
        out = ring[head];
        head = (head + 1) % RING;
        count--;
    }
    xSemaphoreGive(lock);
    return got;
}

State state() { return want ? st : State::OFF; }
uint32_t packets() { return nPackets; }
const char *lastError() { return err; }
int observers()
{
    if (!lock)
        return 0;
    xSemaphoreTake(lock, portMAX_DELAY);
    const int n = listOk ? nObs : 0;
    xSemaphoreGive(lock);
    return n;
}
bool observer(int i, uint8_t key[6])
{
    if (!lock)
        return false;
    xSemaphoreTake(lock, portMAX_DELAY);
    const bool ok = listOk && obs && i >= 0 && i < nObs;
    if (ok)
        memcpy(key, obs[i], hxregion::KEY_LEN);
    xSemaphoreGive(lock);
    return ok;
}
uint32_t busyUs() { return busy; }

uint32_t ask(Who w, const char *u, const char *path)
{
    if (!u || !u[0] || strlen(u) >= sizeof(url) || !path || strncmp(path, "/api/", 5) || strlen(path) >= sizeof(Look::path))
        return 0;
    if (!taskUp)
        bringUp();
    if (!taskUp || !lock)
        return 0;
    uint32_t id = 0;
    xSemaphoreTake(lock, portMAX_DELAY);
    if (!looks) {
        void *m = bigAlloc(2 * sizeof(Look));
        if (m)
            looks = new (m) Look[2];
    }
    if (looks && looks[w].state != Look::QUEUED && looks[w].state != Look::BUSY) {
        if (!want && strcmp(url, u)) { // the feed is off: the task has no address yet, or an old one
            strcpy(url, u);
            moved[0] = 0;
        }
        Look &l = looks[w];
        free(l.body);
        l.body = nullptr;
        l.err[0] = 0;
        strcpy(l.path, path);
        if (!++lookIds)
            lookIds = 1;
        l.id = id = lookIds;
        l.at = millis();
        l.state = Look::QUEUED;
        lookWaiting = true;
    }
    xSemaphoreGive(lock);
    return id;
}

int take(Who w, uint32_t id, char **body, size_t *len, char *e, size_t en)
{
    *body = nullptr;
    *len = 0;
    if (!lock) {
        snprintf(e, en, "gone");
        return -1;
    }
    int r = -1;
    xSemaphoreTake(lock, portMAX_DELAY);
    if (!looks || !id || looks[w].id != id || looks[w].state == Look::IDLE)
        snprintf(e, en, "gone");
    else if (looks[w].state == Look::QUEUED || looks[w].state == Look::BUSY)
        r = 0;
    else {
        Look &l = looks[w];
        if (l.state == Look::DONE && l.body) {
            *body = l.body, *len = l.len;
            l.body = nullptr;
            r = 1;
        } else
            snprintf(e, en, "%s", l.err[0] ? l.err : "failed");
        l.state = Look::IDLE;
    }
    xSemaphoreGive(lock);
    return r;
}

} // namespace hxfeed

#else // a PC (the screen simulator): no network

namespace hxfeed
{
static bool on = false;
void start(const char *, const char *, const char *) { on = true; }
void stop() { on = false; }
bool pop(Item &) { return false; }
State state() { return on ? State::NO_WIFI : State::OFF; }
uint32_t packets() { return 0; }
const char *lastError() { return ""; }
int observers() { return 0; }
bool observer(int, uint8_t *) { return false; }
uint32_t busyUs() { return 0; }
uint32_t ask(Who, const char *, const char *) { return 0; }
int take(Who, uint32_t, char **, size_t *, char *, size_t) { return -1; }
} // namespace hxfeed

#endif
