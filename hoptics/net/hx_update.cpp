// Hoptics-MC "Check for updates" (see hx_update.h). MIT licence.
#include "hx_update.h"
#include <string.h>

#ifndef HX_UPDATE_DEVICE // set per board in platformio.local.ini
#define HX_UPDATE_DEVICE "pc"
#endif
#ifndef HX_UPDATE_ROLE
#define HX_UPDATE_ROLE "companion"
#endif
#ifndef HX_UPDATE_CHANNEL // the channel a fresh node checks: the Download page's tab this build is published on
#define HX_UPDATE_CHANNEL "beta"
#endif
#define HX_UPDATE_SITE "https://languskhan.github.io/hoptics-mt/update/"

namespace hxupd
{
const char *device() { return HX_UPDATE_DEVICE; }
const char *role() { return HX_UPDATE_ROLE; }

namespace
{
bool lower(char c) { return c >= 'a' && c <= 'z'; }
bool digit(char c) { return c >= '0' && c <= '9'; }
bool alnum(char c) { return lower(c) || digit(c) || (c >= 'A' && c <= 'Z'); }
int hexval(char c) { return digit(c) ? c - '0' : (c >= 'a' && c <= 'f') ? c - 'a' + 10 : -1; }

// a value made only of the allowed characters, 1..n-1 long, copied with its NUL
bool word(const char *v, size_t len, char *out, size_t n, const char *extra)
{
    if (!len || len >= n)
        return false;
    for (size_t i = 0; i < len; i++)
        if (!alnum(v[i]) && !strchr(extra, v[i]))
            return false;
    memcpy(out, v, len);
    out[len] = 0;
    return true;
}

bool startsWith(const char *s, const char *p) { return !strncmp(s, p, strlen(p)); }
} // namespace

bool channelOk(const char *c) { return c && (!strcmp(c, "stable") || !strcmp(c, "beta") || !strcmp(c, "testing")); }

bool parseManifest(const char *text, size_t len, Manifest &m, const char *&err)
{
    m = Manifest();
    static const char MAGIC[] = "hoptics-update 1";
    const size_t ML = sizeof(MAGIC) - 1;
    if (!text || len > 2048)
        return err = "The update list is too big", false;
    if (len < ML + 1 || memcmp(text, MAGIC, ML) || (text[ML] != '\n' && text[ML] != '\r'))
        return err = "That isn't a Hoptics update list", false;
    enum { DEV = 1, ROLE = 2, VER = 4, SIZE = 8, SHA = 16, URL = 32, ALL = 63 };
    unsigned seen = 0;
    size_t i = ML;
    while (i < len) {
        // one line: [i, e), without its \r\n
        size_t e = i;
        while (e < len && text[e] != '\n')
            e++;
        size_t end = e;
        if (end > i && text[end - 1] == '\r')
            end--;
        const char *l = text + i;
        const size_t ll = end - i;
        i = e + 1;
        if (!ll)
            continue;
        for (size_t k = 0; k < ll; k++)
            if ((unsigned char)l[k] < 0x20 || (unsigned char)l[k] >= 0x7f)
                return err = "The update list has a stray character", false;
        const char *eq = (const char *)memchr(l, '=', ll);
        if (!eq)
            return err = "The update list has a line it doesn't understand", false;
        const size_t kl = eq - l, vl = ll - kl - 1;
        const char *v = eq + 1;
        auto key = [&](const char *k) { return kl == strlen(k) && !memcmp(l, k, kl); };
        unsigned bit = 0;
        bool ok = true;
        if (key("device")) {
            bit = DEV;
            ok = word(v, vl, m.device, sizeof(m.device), "-");
        } else if (key("role")) {
            bit = ROLE;
            ok = word(v, vl, m.role, sizeof(m.role), "-_");
        } else if (key("version")) {
            bit = VER;
            ok = word(v, vl, m.version, sizeof(m.version), ".+- ");
        } else if (key("size")) {
            bit = SIZE;
            uint32_t s = 0;
            ok = vl >= 1 && vl <= 8;
            for (size_t k = 0; ok && k < vl; k++) {
                ok = digit(v[k]);
                s = s * 10 + (uint32_t)(v[k] - '0'); // 8 digits can't wrap 32 bits
            }
            ok = ok && s >= 64 * 1024 && s <= 16 * 1024 * 1024;
            m.size = s;
        } else if (key("sha256")) {
            bit = SHA;
            ok = vl == 64;
            for (size_t k = 0; ok && k < 32; k++) {
                const int hi = hexval(v[2 * k]), lo = hexval(v[2 * k + 1]);
                ok = hi >= 0 && lo >= 0;
                if (ok)
                    m.sha[k] = (uint8_t)(hi << 4 | lo);
            }
        } else if (key("url")) {
            bit = URL;
            ok = vl < sizeof(m.url);
            if (ok) {
                memcpy(m.url, v, vl);
                m.url[vl] = 0;
                char h[64], p[sizeof(m.url)];
                ok = urlAllowed(m.url, h, sizeof(h), p, sizeof(p));
            }
        } else {
            for (size_t k = 0; k < kl; k++) // a key a later list adds: skipped, if it looks like a key at all
                if (!lower(l[k]) && l[k] != '_')
                    return err = "The update list has a line it doesn't understand", false;
            continue;
        }
        if (!ok)
            return err = "The update list has a value that isn't allowed", false;
        if (seen & bit)
            return err = "The update list says the same thing twice", false;
        seen |= bit;
    }
    if (seen != ALL)
        return err = "The update list is missing something", false;
    return true;
}

bool urlAllowed(const char *url, char *host, size_t hostLen, char *path, size_t pathLen)
{
    static const char HTTPS[] = "https://";
    if (!url || strncmp(url, HTTPS, 8))
        return false;
    const char *h = url + 8, *p = h;
    while (lower(*p) || digit(*p) || *p == '.' || *p == '-')
        p++;
    const size_t hl = p - h;
    if (!hl || hl >= hostLen || *p != '/') // no port, no user@, no ?query right after the host
        return false;
    size_t pl = 0;
    for (const char *q = p; *q; q++, pl++)
        if (!alnum(*q) && !strchr("/._-~+%", *q)) // no ?, #, @, spaces or anything else
            return false;
    if (pl >= pathLen || strstr(p, "/../") || strstr(p, "/./") || strstr(p, "//") || strstr(p, "%2") || strstr(p, "%5"))
        return false;
    memcpy(host, h, hl);
    host[hl] = 0;
    memcpy(path, p, pl + 1);
    // the two places Hoptics publishes builds: this website, and Languskhan's Hoptics repositories as files
    if (!strcmp(host, "languskhan.github.io"))
        return startsWith(path, "/hoptics-mt/");
    if (!strcmp(host, "raw.githubusercontent.com"))
        return startsWith(path, "/Languskhan/hoptics-mc/") || startsWith(path, "/Languskhan/hoptics-mt/");
    return false;
}

const char *stateName(State s)
{
    switch (s) {
    case State::CHECKING: return "checking";
    case State::UP_TO_DATE: return "current";
    case State::AVAILABLE: return "available";
    case State::NONE_PUBLISHED: return "none";
    case State::DOWNLOADING: return "downloading";
    case State::ASKING: return "asking";
    case State::FAILED: return "failed";
    default: return "";
    }
}
} // namespace hxupd

#if defined(ARDUINO_ARCH_ESP32)
#include "hx_log.h"
#include "hx_ota.h"
#include "hx_update_roots.h"
#include <Arduino.h>
#include <HTTPClient.h>
#include <WiFi.h>
#include <WiFiClientSecure.h>
#include <esp_heap_caps.h>
#include <esp_ota_ops.h>
#include <freertos/FreeRTOS.h>
#include <freertos/semphr.h>
#include <freertos/task.h>
#include <mbedtls/sha256.h>
#include <mbedtls/version.h>
#include <nvs.h>

#if MBEDTLS_VERSION_MAJOR >= 3
#define HX_SHA_START(c) mbedtls_sha256_starts(c, 0)
#define HX_SHA_UPDATE(c, d, n) mbedtls_sha256_update(c, d, n)
#define HX_SHA_FINISH(c, o) mbedtls_sha256_finish(c, o)
#else
#define HX_SHA_START(c) mbedtls_sha256_starts_ret(c, 0)
#define HX_SHA_UPDATE(c, d, n) mbedtls_sha256_update_ret(c, d, n)
#define HX_SHA_FINISH(c, o) mbedtls_sha256_finish_ret(c, o)
#endif

namespace hxupd
{
namespace
{
SemaphoreHandle_t lock = nullptr;
Status st;
Manifest man; // the last check's answer (AVAILABLE)
volatile bool busy = false;
enum class Job : uint8_t { CHECK, INSTALL } job;
uint32_t lastCheck = 0;

void setState(State s, const char *err = nullptr)
{
    xSemaphoreTake(lock, portMAX_DELAY);
    st.state = s;
    if (err) {
        strncpy(st.err, err, sizeof(st.err) - 1);
        st.err[sizeof(st.err) - 1] = 0;
    }
    xSemaphoreGive(lock);
}
void fail(const char *err)
{
    hxlog::line("update: %s", err);
    setState(State::FAILED, err);
}

void saveChannel(const char *c)
{
    nvs_handle_t h;
    if (nvs_open("hx_upd", NVS_READWRITE, &h) == ESP_OK) {
        nvs_set_str(h, "chan", c);
        nvs_commit(h);
        nvs_close(h);
    }
}
void loadChannel(char *out, size_t n)
{
    nvs_handle_t h;
    size_t len = n;
    if (nvs_open("hx_upd", NVS_READONLY, &h) == ESP_OK) {
        const bool ok = nvs_get_str(h, "chan", out, &len) == ESP_OK && channelOk(out);
        nvs_close(h);
        if (ok)
            return;
    }
    strncpy(out, HX_UPDATE_CHANNEL, n - 1);
    out[n - 1] = 0;
}

// one HTTPS GET to an allowed address, following at most three redirects to allowed addresses. On success the body is
// ready to read from http's stream, and len is its Content-Length (never "unknown": a build must be checked whole)
bool open(const char *url0, HTTPClient &http, WiFiClientSecure &tls, int32_t &len, const char *&err)
{
    char url[sizeof(Manifest::url)], host[64], path[sizeof(Manifest::url)];
    strncpy(url, url0, sizeof(url) - 1);
    url[sizeof(url) - 1] = 0;
    for (int hop = 0; hop < 4; hop++) {
        if (!urlAllowed(url, host, sizeof(host), path, sizeof(path)))
            return err = "The update address isn't one Hoptics publishes to", false;
        http.end();
        http.setReuse(false);
        http.setTimeout(15000);
        http.setConnectTimeout(15000);
        http.setFollowRedirects(HTTPC_DISABLE_FOLLOW_REDIRECTS); // each hop is checked here instead
        http.setUserAgent("Hoptics-MC/" HOPTICS_VERSION);
        if (!http.begin(tls, url))
            return err = "Couldn't start the download", false;
        static const char *KEYS[] = {"Location"};
        http.collectHeaders(KEYS, 1);
        const int code = http.GET();
        if (code == 301 || code == 302 || code == 303 || code == 307 || code == 308) {
            String to = http.header("Location");
            if (to.length() >= sizeof(url))
                return err = "The download was sent somewhere unexpected", false;
            strcpy(url, to.c_str());
            continue;
        }
        if (code == 404)
            return err = "not published", false; // the caller says it in its own words
        if (code < 0) {
            char m[48];
            if (tls.lastError(m, sizeof(m)) != 0)
                hxlog::line("update: secure link failed: %.40s", m);
            return err = "Couldn't reach the Hoptics website: check the Wi-Fi has internet", false;
        }
        if (code != 200)
            return err = "The Hoptics website didn't answer properly: try again later", false;
        len = http.getSize();
        if (len <= 0)
            return err = "The Hoptics website didn't say how big the file is", false;
        return true;
    }
    return err = "The download was redirected too many times", false;
}

// reads exactly len bytes, a piece at a time; false on a stall (15 s) or a dropped link
template <typename F> bool readAll(HTTPClient &http, uint32_t len, uint8_t *buf, size_t bufLen, F piece)
{
    WiFiClient *s = http.getStreamPtr();
    uint32_t got = 0, quiet = millis();
    while (s && got < len) {
        const int avail = s->available();
        if (avail <= 0) {
            if (!s->connected() || millis() - quiet > 15000)
                return false;
            vTaskDelay(pdMS_TO_TICKS(5));
            continue;
        }
        size_t want = len - got < bufLen ? len - got : bufLen;
        if ((size_t)avail < want)
            want = avail;
        const int n = s->read(buf, want);
        if (n <= 0)
            continue;
        got += n;
        quiet = millis();
        if (!piece(buf, (size_t)n, got))
            return false;
    }
    return got == len;
}

// the running build is exactly the published file: the same SHA-256 over the same number of bytes of its slot
bool runningIs(const Manifest &m)
{
    const esp_partition_t *run = esp_ota_get_running_partition();
    if (!run || m.size > run->size)
        return false;
    uint8_t *buf = (uint8_t *)malloc(4096), out[32];
    if (!buf)
        return false;
    mbedtls_sha256_context c;
    mbedtls_sha256_init(&c);
    HX_SHA_START(&c);
    bool ok = true;
    for (uint32_t off = 0; ok && off < m.size; off += 4096) {
        const uint32_t n = m.size - off < 4096 ? m.size - off : 4096;
        ok = esp_partition_read(run, off, buf, n) == ESP_OK;
        if (ok)
            HX_SHA_UPDATE(&c, buf, n);
        if (!(off & 0xFFFF))
            vTaskDelay(1); // let the other tasks in
    }
    HX_SHA_FINISH(&c, out);
    mbedtls_sha256_free(&c);
    free(buf);
    return ok && !memcmp(out, m.sha, 32);
}

void doCheck(HTTPClient &http, WiFiClientSecure &tls)
{
    char url[160];
    snprintf(url, sizeof(url), HX_UPDATE_SITE "%s/%s/%s.txt", st.channel, device(), role());
    hxlog::line("update: checking the %s channel", st.channel);
    int32_t len = 0;
    const char *err = nullptr;
    if (!open(url, http, tls, len, err)) {
        if (!strcmp(err, "not published"))
            return setState(State::NONE_PUBLISHED);
        return fail(err);
    }
    if (len > 2048)
        return fail("The update list is too big");
    char text[2049];
    uint8_t piece[256];
    size_t at = 0;
    if (!readAll(http, (uint32_t)len, piece, sizeof(piece), [&](const uint8_t *d, size_t n, uint32_t) {
            if (n > sizeof(text) - 1 - at)
                return false;
            memcpy(text + at, d, n);
            at += n;
            return true;
        }))
        return fail("The update list stopped part way");
    text[at] = 0;
    Manifest m;
    if (!parseManifest(text, at, m, err))
        return fail(err);
    if (strcmp(m.device, device()) || strcmp(m.role, role()))
        return fail("The update list is for a different board");
    if (runningIs(m)) {
        hxlog::line("update: %s is the newest on %s, already running", m.version, st.channel);
        xSemaphoreTake(lock, portMAX_DELAY);
        strcpy(st.version, m.version);
        st.sizeKB = m.size / 1024;
        st.state = State::UP_TO_DATE;
        xSemaphoreGive(lock);
        return;
    }
    hxlog::line("update: %s (%u KB) is published on %s", m.version, (unsigned)(m.size / 1024), st.channel);
    xSemaphoreTake(lock, portMAX_DELAY);
    man = m;
    strcpy(st.version, m.version);
    st.sizeKB = m.size / 1024;
    st.state = State::AVAILABLE;
    xSemaphoreGive(lock);
}

void doInstall(HTTPClient &http, WiFiClientSecure &tls)
{
    const Manifest m = man;
    int32_t len = 0;
    const char *err = nullptr;
    if (!open(m.url, http, tls, len, err))
        return fail(!strcmp(err, "not published") ? "The build is gone from the website: check again" : err);
    if ((uint32_t)len != m.size)
        return fail("The download isn't the size the website published: not installed");
    static hxota::Upload up;
    if (!hxota::begin(up, m.size, err))
        return fail(err);
    hxlog::line("update: downloading %s", m.version);
    uint8_t *buf = (uint8_t *)malloc(4096);
    if (!buf) {
        hxota::abort(up);
        return fail("Not enough memory to download: try again");
    }
    mbedtls_sha256_context c;
    mbedtls_sha256_init(&c);
    HX_SHA_START(&c);
    const bool whole = readAll(http, m.size, buf, 4096, [&](const uint8_t *d, size_t n, uint32_t got) {
        HX_SHA_UPDATE(&c, d, n);
        if (!hxota::write(up, d, n, err))
            return false;
        const uint8_t pct = (uint8_t)((uint64_t)got * 100 / m.size);
        if (pct != st.pct) {
            xSemaphoreTake(lock, portMAX_DELAY);
            st.pct = pct;
            xSemaphoreGive(lock);
        }
        return true;
    });
    uint8_t sum[32];
    HX_SHA_FINISH(&c, sum);
    mbedtls_sha256_free(&c);
    free(buf);
    if (!whole) {
        hxota::abort(up);
        return fail(err ? err : "The download stopped part way: try again");
    }
    if (memcmp(sum, m.sha, 32)) { // the published SHA-256: anything else written is thrown away
        hxota::abort(up);
        return fail("The download doesn't match the published SHA-256: not installed");
    }
    char from[64];
    snprintf(from, sizeof(from), "Hoptics %s (%s)", m.version, st.channel);
    hxota::setFrom(from);
    if (!hxota::finish(up, err)) // the board and the image's own checks; then the node asks on its screen
        return fail(err);
    hxlog::line("update: %s downloaded and checked (SHA-256 matches)", m.version);
    setState(State::ASKING);
}

void task(void *)
{
    // on the heap: a TLS client is too big for a task's stack
    WiFiClientSecure *tls = new WiFiClientSecure();
    HTTPClient *http = new HTTPClient();
    if (tls && http) {
        tls->setCACert(HOPTICS_UPDATE_ROOTS);
        tls->setHandshakeTimeout(15);
        if (job == Job::CHECK)
            doCheck(*http, *tls);
        else
            doInstall(*http, *tls);
        http->end();
        tls->stop();
    } else
        fail("Not enough memory: try again");
    delete http;
    delete tls;
    busy = false;
    vTaskDelete(nullptr);
}

bool start(Job j, const char *&err)
{
    if (!lock)
        lock = xSemaphoreCreateMutex();
    if (!lock)
        return err = "Not enough memory", false;
    if (busy)
        return err = "Already checking or downloading", false;
    if (WiFi.status() != WL_CONNECTED)
        return err = "Connect to Wi-Fi with internet first", false;
    if (heap_caps_get_free_size(MALLOC_CAP_INTERNAL) < 40 * 1024)
        return err = "Not enough free memory now: turn the live feed off and try again", false;
    if (hxota::waiting() || hxota::restartWanted)
        return err = "An update is already waiting on the node's screen", false;
    busy = true;
    job = j;
    if (xTaskCreatePinnedToCore(task, "hoptics-update", 16 * 1024, nullptr, 1, nullptr, tskNO_AFFINITY) != pdPASS) {
        busy = false;
        return err = "Not enough memory", false;
    }
    return true;
}
} // namespace

bool check(const char *channel, const char *&err)
{
    if (channel && *channel && !channelOk(channel))
        return err = "Unknown channel", false;
    if (lastCheck && millis() - lastCheck < 10000)
        return err = "Checked a moment ago: wait a few seconds", false;
    if (!lock)
        lock = xSemaphoreCreateMutex();
    if (!lock || busy)
        return err = busy ? "Already checking or downloading" : "Not enough memory", false;
    xSemaphoreTake(lock, portMAX_DELAY);
    if (channel && *channel) {
        strcpy(st.channel, channel);
        saveChannel(channel);
    } else
        loadChannel(st.channel, sizeof(st.channel));
    xSemaphoreGive(lock);
    if (!start(Job::CHECK, err))
        return false;
    lastCheck = millis() | 1;
    setState(State::CHECKING, "");
    return true;
}

bool install(const char *&err)
{
    if (!lock || st.state != State::AVAILABLE)
        return err = "Check for updates first", false;
    if (!start(Job::INSTALL, err))
        return false;
    xSemaphoreTake(lock, portMAX_DELAY);
    st.pct = 0;
    st.state = State::DOWNLOADING;
    st.err[0] = 0;
    xSemaphoreGive(lock);
    return true;
}

Status status()
{
    if (!lock) {
        Status s;
        loadChannel(s.channel, sizeof(s.channel));
        return s;
    }
    xSemaphoreTake(lock, portMAX_DELAY);
    Status s = st;
    xSemaphoreGive(lock);
    if (!s.channel[0])
        loadChannel(s.channel, sizeof(s.channel));
    // the question on the screen has been answered (or dropped): the check starts over
    if (s.state == State::ASKING && !hxota::waiting())
        s.state = hxota::restartWanted ? State::ASKING : State::IDLE;
    return s;
}
} // namespace hxupd

#else // a PC: no downloads

namespace hxupd
{
bool check(const char *, const char *&err) { return err = "No updates on a PC", false; }
bool install(const char *&err) { return err = "No updates on a PC", false; }
Status status() { return Status(); }
} // namespace hxupd

#endif
