// Hoptics M7: the dashboard over HTTPS. Off by default; when it's on, a small TLS front door on port 443 decrypts each
// browser connection and passes it to the node's own web server on 127.0.0.1:80, and plain http:// from the network is
// sent to https://. The node makes its own P-256 key and self-signed certificate the first time (kept in NVS) and shows
// the certificate's SHA-256 fingerprint so you can check the browser is talking to your node. Taken from Hoptics-MC's
// hx_tls (same key and certificate rules). MIT licence.
#ifdef HOPTICS_M7

#include <Arduino.h>
#include <Preferences.h>
#include <esp_random.h>
#include <esp_heap_caps.h>
#include <lwip/sockets.h>
#include <mbedtls/ecp.h>
#include <mbedtls/oid.h>
#include <mbedtls/pk.h>
#include <mbedtls/sha256.h>
#include <mbedtls/ssl.h>
#include <mbedtls/version.h>
#include <mbedtls/x509_crt.h>
#include <mbedtls/net_sockets.h>
#if defined(MBEDTLS_SSL_TICKET_C)
#include <mbedtls/ssl_ticket.h>
#elif defined(MBEDTLS_SSL_CACHE_C)
#include <mbedtls/ssl_cache.h>
#endif
#include <errno.h>
#include <time.h>
#include "HopticsData.h"
#include "HopticsPure.h"

namespace hx {
namespace {

constexpr int kSess = 3;                 // browser connections at once
constexpr uint32_t kIdleMs = 30000;      // a connection with nothing moving is closed
constexpr uint32_t kKeepMs = 15000;      // ... or sooner when it's only waiting for the browser's next request
constexpr size_t kHdrMax = 1024;         // the longest reply header the front door rewrites
constexpr uint32_t kHandshakeMs = 10000;

bool want = false, loaded = false, running = false;
volatile bool proven = false;   // the front door reached the page once: only then is plain HTTP redirected
mbedtls_ssl_config conf;
mbedtls_x509_crt crt;
mbedtls_pk_context key;
#if defined(MBEDTLS_SSL_TICKET_C)
mbedtls_ssl_ticket_context tickets;   // a browser that does reconnect (after the keep-alive below runs out)
#elif defined(MBEDTLS_SSL_CACHE_C)    // resumes its session, which skips the slow key maths
mbedtls_ssl_cache_context cache;
#endif
uint8_t der[640];
size_t der_len = 0;
char fp[96] = "";
char last_err[48] = "";
uint32_t n_ok = 0, n_fail = 0;

int rng(void*, unsigned char* out, size_t n) { esp_fill_random(out, n); return 0; }

bool clockKnown(time_t& now) { now = time(nullptr); return now > 1735689600; }

void stamp(char out[16], time_t t) {
  struct tm g;
  gmtime_r(&t, &g);
  strftime(out, 16, "%Y%m%d%H%M%S", &g);
}

// a new P-256 key and a self-signed certificate (800 days, serverAuth)
bool make(Preferences& nv) {
  mbedtls_pk_context k;
  mbedtls_pk_init(&k);
  mbedtls_x509write_cert w;
  mbedtls_x509write_crt_init(&w);
  mbedtls_mpi serial;
  mbedtls_mpi_init(&serial);
  static uint8_t buf[1024];
  bool done = false;
  do {
    if (mbedtls_pk_setup(&k, mbedtls_pk_info_from_type(MBEDTLS_PK_ECKEY)) ||
        mbedtls_ecp_gen_key(MBEDTLS_ECP_DP_SECP256R1, mbedtls_pk_ec(k), rng, nullptr)) break;
    static const char dn[] = "CN=Hoptics M7,O=Hoptics";
    static const char name[] = "hoptics-m7.local";
    time_t now;
    if (!clockKnown(now)) now = 1767225600;
    char from[16], to[16];
    stamp(from, now - 86400);
    stamp(to, now - 86400 + 800 * 86400);
    uint8_t sn[16];
    esp_fill_random(sn, sizeof(sn));
    sn[0] &= 0x7f;
    const size_t nl = sizeof(name) - 1;
    uint8_t san[4 + sizeof(name)] = {0x30, (uint8_t)(nl + 2), 0x82, (uint8_t)nl};
    memcpy(san + 4, name, nl);
    static const uint8_t eku[] = {0x30, 0x0a, 0x06, 0x08, 0x2b, 0x06, 0x01, 0x05, 0x05, 0x07, 0x03, 0x01};
    mbedtls_x509write_crt_set_version(&w, MBEDTLS_X509_CRT_VERSION_3);
    mbedtls_x509write_crt_set_md_alg(&w, MBEDTLS_MD_SHA256);
    mbedtls_x509write_crt_set_subject_key(&w, &k);
    mbedtls_x509write_crt_set_issuer_key(&w, &k);
    if (mbedtls_mpi_read_binary(&serial, sn, sizeof(sn)) || mbedtls_x509write_crt_set_serial(&w, &serial) ||
        mbedtls_x509write_crt_set_subject_name(&w, dn) || mbedtls_x509write_crt_set_issuer_name(&w, dn) ||
        mbedtls_x509write_crt_set_validity(&w, from, to) || mbedtls_x509write_crt_set_basic_constraints(&w, 0, -1) ||
        mbedtls_x509write_crt_set_key_usage(&w, MBEDTLS_X509_KU_DIGITAL_SIGNATURE) ||
        mbedtls_x509write_crt_set_extension(&w, MBEDTLS_OID_SUBJECT_ALT_NAME, MBEDTLS_OID_SIZE(MBEDTLS_OID_SUBJECT_ALT_NAME), 0,
                                            san, nl + 4) ||
        mbedtls_x509write_crt_set_extension(&w, MBEDTLS_OID_EXTENDED_KEY_USAGE, MBEDTLS_OID_SIZE(MBEDTLS_OID_EXTENDED_KEY_USAGE), 0,
                                            eku, sizeof(eku))) break;
    int n = mbedtls_x509write_crt_der(&w, buf, sizeof(buf), rng, nullptr);
    if (n <= 0 || (size_t)n > sizeof(der)) break;
    nv.putBytes("crt", buf + sizeof(buf) - n, n);
    n = mbedtls_pk_write_key_der(&k, buf, sizeof(buf));
    if (n <= 0) break;
    nv.putBytes("key", buf + sizeof(buf) - n, n);
    done = true;
  } while (false);
  memset(buf, 0, sizeof(buf));
  mbedtls_mpi_free(&serial);
  mbedtls_x509write_crt_free(&w);
  mbedtls_pk_free(&k);
  return done;
}

bool loadCert(Preferences& nv) {
  static uint8_t k[256];
  der_len = nv.getBytes("crt", der, sizeof(der));
  const size_t kl = nv.getBytes("key", k, sizeof(k));
  mbedtls_x509_crt_free(&crt);
  mbedtls_x509_crt_init(&crt);
  mbedtls_pk_free(&key);
  mbedtls_pk_init(&key);
  if (!der_len || !kl || mbedtls_x509_crt_parse_der(&crt, der, der_len)) { memset(k, 0, sizeof(k)); return false; }
#if MBEDTLS_VERSION_MAJOR >= 3
  const int r = mbedtls_pk_parse_key(&key, k, kl, nullptr, 0, rng, nullptr);
#else
  const int r = mbedtls_pk_parse_key(&key, k, kl, nullptr, 0);
#endif
  memset(k, 0, sizeof(k));
  return r == 0;
}

bool handshakeOver(const mbedtls_ssl_context& ssl) {
#if MBEDTLS_VERSION_NUMBER >= 0x03020000
  return mbedtls_ssl_is_handshake_over(&ssl);
#elif MBEDTLS_VERSION_MAJOR >= 3
  return ssl.MBEDTLS_PRIVATE(state) == MBEDTLS_SSL_HANDSHAKE_OVER;
#else
  return ssl.state == MBEDTLS_SSL_HANDSHAKE_OVER;
#endif
}

// The node's web server answers one request per connection and then closes it ("Connection: close"). Doing a TLS
// handshake for every request kept the node busy (the page polls every few seconds) and most handshakes ended up
// cut short. So the front door keeps the browser's TLS connection open between replies: when a reply's length is
// known (Content-Length or chunked) its Connection header is rewritten to keep-alive, and the browser's next request
// goes to a fresh connection to the web server. Replies of unknown length still close as before.
struct Sess {
  bool used, ready;
  int fd, up;            // browser socket, and the socket to our own web server (-1 between requests)
  uint32_t at;           // last time anything moved
  bool hdr_done;         // the current reply's header has gone to the browser
  bool keep;             // ... and it lets the browser's connection stay open
  uint32_t owe;          // body bytes of the current reply still to come (keep-alive replies: from Content-Length)
  uint16_t hlen;
  char hdr[kHdrMax];     // the current reply's header, gathered until it ends
  mbedtls_ssl_context ssl;
};
Sess* sess = nullptr;    // kSess of them, in PSRAM
// who is behind each connection to our own web server: written here, read by its task for the wrong-password count
struct Behind { volatile uint32_t ip; volatile uint16_t port; } behind[kSess] = {};
uint32_t from_ip[kSess] = {};

int bioSend(void* c, const unsigned char* b, size_t n) {
  const int r = lwip_send(((Sess*)c)->fd, b, n, 0);
  if (r >= 0) return r;
  return errno == EAGAIN || errno == EWOULDBLOCK ? MBEDTLS_ERR_SSL_WANT_WRITE : MBEDTLS_ERR_NET_SEND_FAILED;
}
int bioRecv(void* c, unsigned char* b, size_t n) {
  const int r = lwip_recv(((Sess*)c)->fd, b, n, 0);
  if (r >= 0) return r;
  return errno == EAGAIN || errno == EWOULDBLOCK ? MBEDTLS_ERR_SSL_WANT_READ : MBEDTLS_ERR_NET_RECV_FAILED;
}

void closeSess(Sess& s) {
  if (!s.used) return;
  if (s.ready) mbedtls_ssl_close_notify(&s.ssl);
  mbedtls_ssl_free(&s.ssl);
  if (s.fd >= 0) lwip_close(s.fd);
  if (s.up >= 0) lwip_close(s.up);
  s.used = s.ready = false;
  s.fd = s.up = -1;
}

void nonblock(int fd) {
  const int f = lwip_fcntl(fd, F_GETFL, 0);
  lwip_fcntl(fd, F_SETFL, f | O_NONBLOCK);
}

int openUpstream(int slot) {
  const int up = lwip_socket(AF_INET, SOCK_STREAM, IPPROTO_TCP);
  if (up < 0) return -1;
  struct sockaddr_in a = {};
  a.sin_family = AF_INET;
  a.sin_port = htons(80);
  a.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
  struct timeval tv = {2, 0};
  lwip_setsockopt(up, SOL_SOCKET, SO_SNDTIMEO, &tv, sizeof(tv));
  if (lwip_connect(up, (struct sockaddr*)&a, sizeof(a)) != 0) { lwip_close(up); return -1; }
  struct sockaddr_in me = {};
  socklen_t ml = sizeof(me);
  behind[slot].port = 0;
  if (lwip_getsockname(up, (struct sockaddr*)&me, &ml) == 0) {
    behind[slot].ip = from_ip[slot];
    behind[slot].port = ntohs(me.sin_port);
  }
  nonblock(up);
  return up;
}

void fail(const char* what, int code) {
  n_fail++;
  snprintf(last_err, sizeof(last_err), "%s (-0x%04X)", what, (unsigned)(code < 0 ? -code : code));
}

bool sendAll(Sess& s, const uint8_t* b, size_t n) {   // to the browser
  size_t off = 0;
  const uint32_t t0 = millis();
  while (off < n) {
    const int w = mbedtls_ssl_write(&s.ssl, b + off, n - off);
    if (w > 0) { off += w; continue; }
    if ((w == MBEDTLS_ERR_SSL_WANT_WRITE || w == MBEDTLS_ERR_SSL_WANT_READ) && millis() - t0 < 5000) { vTaskDelay(1); continue; }
    return false;
  }
  return true;
}

void newReply(Sess& s) { s.hdr_done = false; s.keep = false; s.owe = 0; s.hlen = 0; }

// body bytes of a keep-alive reply: counted against its Content-Length; more than promised drops the connection
bool body(Sess& s, const uint8_t* b, size_t n) {
  if (!n) return true;
  if (s.keep) {
    if (n > s.owe) return false;
    s.owe -= (uint32_t)n;
  }
  return sendAll(s, b, n);
}

// a piece of the web server's reply: the header is gathered and rewritten, the rest passes straight on
bool toBrowser(Sess& s, const uint8_t* b, size_t n) {
  while (!s.hdr_done) {
    const size_t room = kHdrMax - s.hlen, take = n < room ? n : room;
    memcpy(s.hdr + s.hlen, b, take);
    s.hlen += take;
    b += take;
    n -= take;
    const size_t end = hxp::headerEnd(s.hdr, s.hlen);
    if (!end) {
      if (s.hlen < kHdrMax) return true;   // wait for the rest of the header (n is 0 here)
      s.hdr_done = true;                   // too long to rewrite: pass it on as it is and close after the reply
      s.keep = false;
      if (!sendAll(s, (const uint8_t*)s.hdr, s.hlen)) return false;
      break;
    }
    // "HTTP/1.1 100 Continue" and other 1xx (not 101): passed on as it is, and the real header follows
    const bool interim = end >= 12 && s.hdr[9] == '1' && !(s.hdr[10] == '0' && s.hdr[11] == '1');
    const size_t rest = s.hlen - end;   // what came after this header
    if (interim) {
      if (!sendAll(s, (const uint8_t*)s.hdr, end)) return false;
      memmove(s.hdr, s.hdr + end, rest);
      s.hlen = (uint16_t)rest;
      continue;
    }
    static char out[kHdrMax + 64];
    const size_t ol = hxp::rewriteHeader(s.hdr, end, out, sizeof(out), &s.keep, &s.owe);
    if (!ol) { s.keep = false; s.owe = 0; }
    if (!(ol ? sendAll(s, (const uint8_t*)out, ol) : sendAll(s, (const uint8_t*)s.hdr, end))) return false;
    s.hdr_done = true;
    if (!body(s, (const uint8_t*)s.hdr + end, rest)) return false;
  }
  return body(s, b, n);
}

// moves what's waiting each way; false when the connection is finished
bool pump(Sess& s) {
  static uint8_t buf[1460];
  bool moved = false;
  for (int i = 0; i < 8; i++) {   // browser -> node
    const int r = mbedtls_ssl_read(&s.ssl, buf, sizeof(buf));
    if (r == MBEDTLS_ERR_SSL_WANT_READ || r == MBEDTLS_ERR_SSL_WANT_WRITE) break;
    if (r <= 0) return false;      // closed, or an error
    // a keep-alive reply still owed bytes and the browser sent more: out of step (or an early reply to a request
    // whose body is still coming), so drop the connection rather than pass those bytes on as a new request
    if (s.up >= 0 && s.hdr_done && s.keep) return false;
    if (s.up < 0) {
      s.up = openUpstream((int)(&s - sess));
      if (s.up < 0) { fail("couldn't reach the web page", 0); return false; }
      newReply(s);
    }
    int off = 0;
    const uint32_t t0 = millis();
    while (off < r) {
      const int w = lwip_send(s.up, buf + off, r - off, 0);
      if (w > 0) { off += w; continue; }
      if (w < 0 && (errno == EAGAIN || errno == EWOULDBLOCK) && millis() - t0 < 10000) { vTaskDelay(1); continue; }
      return false;   // the page stopped taking data (or an update is stuck): drop this connection
    }
    moved = true;
  }
  for (int i = 0; i < 8 && s.up >= 0; i++) {   // node -> browser
    const int r = lwip_recv(s.up, buf, sizeof(buf), 0);
    if (r < 0 && (errno == EAGAIN || errno == EWOULDBLOCK)) break;
    if (r == 0) {   // the web server closed before the reply was complete (or a reply of unknown length ended)
      return false;   // cut off: closing tells the browser at once instead of leaving it waiting
    }
    if (r < 0) return false;
    if (!toBrowser(s, buf, (size_t)r)) return false;
    moved = true;
    if (s.hdr_done && s.keep && !s.owe) {   // the whole reply has gone: the next browser bytes are a new request
      lwip_close(s.up);
      s.up = -1;
      break;
    }
  }
  if (moved) s.at = millis();
  return millis() - s.at < (s.up < 0 ? kKeepMs : kIdleMs);
}

void task(void*) {
  const int ls = lwip_socket(AF_INET, SOCK_STREAM, IPPROTO_TCP);
  struct sockaddr_in a = {};
  a.sin_family = AF_INET;
  a.sin_port = htons(443);
  a.sin_addr.s_addr = htonl(INADDR_ANY);
  const int one = 1;
  if (ls >= 0) lwip_setsockopt(ls, SOL_SOCKET, SO_REUSEADDR, &one, sizeof(one));
  if (ls < 0 || lwip_bind(ls, (struct sockaddr*)&a, sizeof(a)) || lwip_listen(ls, 4)) {
    snprintf(last_err, sizeof(last_err), "couldn't open port 443");
    if (ls >= 0) lwip_close(ls);
    running = false;
    vTaskDelete(nullptr);
    return;
  }
  nonblock(ls);
  {  // self-test: if this node can't reach its own page, stay off rather than redirect everyone to a dead door
    int up = -1;
    for (int i = 0; i < 5 && up < 0; i++) { up = openUpstream(0); if (up < 0) vTaskDelay(pdMS_TO_TICKS(1000)); }
    if (up < 0) {
      snprintf(last_err, sizeof(last_err), "can't reach the page internally: HTTPS stays off");
      lwip_close(ls);
      running = false;
      vTaskDelete(nullptr);
      return;
    }
    lwip_close(up);
    proven = true;
  }
  for (;;) {
    fd_set rd;
    FD_ZERO(&rd);
    bool free_slot = false, spare = false;   // spare: a kept-open connection that's only waiting, which can give way
    for (int i = 0; i < kSess; i++) {
      if (!sess[i].used) free_slot = true;
      else if (sess[i].ready && sess[i].up < 0) spare = true;
    }
    if (free_slot || spare) FD_SET(ls, &rd);
    int mx = ls;
    bool buffered = false;
    for (int i = 0; i < kSess; i++) {
      Sess& s = sess[i];
      if (!s.used) continue;
      FD_SET(s.fd, &rd);
      if (s.fd > mx) mx = s.fd;
      if (s.up >= 0) { FD_SET(s.up, &rd); if (s.up > mx) mx = s.up; }
      if (s.ready && mbedtls_ssl_get_bytes_avail(&s.ssl)) buffered = true;
    }
    struct timeval tv = {0, buffered ? 0 : 200000};
    lwip_select(mx + 1, &rd, nullptr, nullptr, &tv);

    bool room = false;
    for (int i = 0; i < kSess; i++) if (!sess[i].used) room = true;
    if (!room && FD_ISSET(ls, &rd)) {   // all taken: a new browser (or another tab) gets the longest-waiting kept one
      int v = -1;
      uint32_t oldest = 0;
      for (int i = 0; i < kSess; i++) {
        const Sess& c = sess[i];
        if (!c.used || !c.ready || c.up >= 0) continue;
        if (FD_ISSET(c.fd, &rd) || mbedtls_ssl_get_bytes_avail(&c.ssl)) continue;   // its next request is already here
        const uint32_t age = millis() - c.at;
        if (v < 0 || age > oldest) { v = i; oldest = age; }
      }
      if (v >= 0) { closeSess(sess[v]); room = true; }
    }
    if (room && FD_ISSET(ls, &rd)) {   // when full, connections wait in the listen queue until one closes
      struct sockaddr_in from;
      socklen_t fl = sizeof(from);
      const int fd = lwip_accept(ls, (struct sockaddr*)&from, &fl);
      if (fd >= 0) {
        int slot = -1;
        for (int i = 0; i < kSess; i++) if (!sess[i].used) { slot = i; break; }
        if (slot < 0) {
          lwip_close(fd);
        } else {
          Sess& s = sess[slot];
          memset(&s, 0, sizeof(s));
          s.used = true;
          s.fd = fd;
          from_ip[slot] = from.sin_addr.s_addr;
          s.up = -1;
          s.at = millis();
          nonblock(fd);
          mbedtls_ssl_init(&s.ssl);
          const int r = mbedtls_ssl_setup(&s.ssl, &conf);
          if (r) { fail("TLS setup", r); closeSess(s); }
          else mbedtls_ssl_set_bio(&s.ssl, &s, bioSend, bioRecv, nullptr);
        }
      }
    }

    for (int i = 0; i < kSess; i++) {
      Sess& s = sess[i];
      if (!s.used) continue;
      if (!s.ready) {
        // the handshake, a step at a time with a tick between so the idle task isn't starved
        const int r = mbedtls_ssl_handshake_step(&s.ssl);
        if (!r && handshakeOver(s.ssl)) {
          s.up = -1;   // opened when the first request arrives (browsers open spare connections they may not use)
          s.ready = true;
          s.at = millis();
          n_ok++;
        } else if (r && r != MBEDTLS_ERR_SSL_WANT_READ && r != MBEDTLS_ERR_SSL_WANT_WRITE) {
          fail("handshake failed", r);
          closeSess(s);
        } else if (millis() - s.at > kHandshakeMs) {
          fail("handshake timed out", 0);
          closeSess(s);
        }
        continue;
      }
      if (!pump(s)) closeSess(s);
    }
    vTaskDelay(1);
  }
}

void loadWant() {
  if (loaded) return;
  loaded = true;
  Preferences p;
  if (p.begin("hxtls", true)) { want = p.getBool("on", false); p.end(); }
}

}  // namespace

// called once at start-up with the network up; does nothing unless HTTPS is turned on
void tlsBegin() {
  static bool tried = false;   // once per boot: a failed start isn't retried (it would leak the TLS setup each time)
  loadWant();
  if (!want || running || tried) return;
  tried = true;
  Preferences nv;
  if (!nv.begin("hxtls", false)) { snprintf(last_err, sizeof(last_err), "can't open storage"); return; }
  if (!loadCert(nv)) {
    if (!make(nv) || !loadCert(nv)) { nv.end(); snprintf(last_err, sizeof(last_err), "couldn't make the certificate"); return; }
  }
  nv.end();
  uint8_t h[32];
#if MBEDTLS_VERSION_MAJOR >= 3
  mbedtls_sha256(der, der_len, h, 0);
#else
  mbedtls_sha256_ret(der, der_len, h, 0);
#endif
  for (int i = 0; i < 32; i++) snprintf(fp + i * 3, 4, i < 31 ? "%02X:" : "%02X", h[i]);
  mbedtls_ssl_config_init(&conf);
  if (mbedtls_ssl_config_defaults(&conf, MBEDTLS_SSL_IS_SERVER, MBEDTLS_SSL_TRANSPORT_STREAM, MBEDTLS_SSL_PRESET_DEFAULT) ||
      mbedtls_ssl_conf_own_cert(&conf, &crt, &key)) {
    snprintf(last_err, sizeof(last_err), "TLS setup failed");
    return;
  }
  mbedtls_ssl_conf_rng(&conf, rng, nullptr);
#if defined(MBEDTLS_SSL_TICKET_C)
  mbedtls_ssl_ticket_init(&tickets);
  if (!mbedtls_ssl_ticket_setup(&tickets, rng, nullptr, MBEDTLS_CIPHER_AES_128_GCM, 12 * 3600))
    mbedtls_ssl_conf_session_tickets_cb(&conf, mbedtls_ssl_ticket_write, mbedtls_ssl_ticket_parse, &tickets);
#elif defined(MBEDTLS_SSL_CACHE_C)
  mbedtls_ssl_cache_init(&cache);
  mbedtls_ssl_conf_session_cache(&conf, &cache, mbedtls_ssl_cache_get, mbedtls_ssl_cache_set);
#endif
  // P-256 only: the curve the key is on, with mbedTLS's fast reduction for it (X25519, which browsers ask for first,
  // is far slower here)
#if MBEDTLS_VERSION_MAJOR >= 3
  static const uint16_t groups[] = {MBEDTLS_SSL_IANA_TLS_GROUP_SECP256R1, MBEDTLS_SSL_IANA_TLS_GROUP_NONE};
  mbedtls_ssl_conf_groups(&conf, groups);
#else
  static const mbedtls_ecp_group_id curves[] = {MBEDTLS_ECP_DP_SECP256R1, MBEDTLS_ECP_DP_NONE};
  mbedtls_ssl_conf_curves(&conf, curves);
  mbedtls_ssl_conf_min_version(&conf, MBEDTLS_SSL_MAJOR_VERSION_3, MBEDTLS_SSL_MINOR_VERSION_3);   // TLS 1.2 and up
#endif
  sess = (Sess*)heap_caps_calloc(kSess, sizeof(Sess), MALLOC_CAP_SPIRAM);
  if (!sess) { snprintf(last_err, sizeof(last_err), "out of memory"); return; }
  for (int i = 0; i < kSess; i++) { sess[i].fd = sess[i].up = -1; }
  running = true;
  if (xTaskCreatePinnedToCore(task, "hx_tls", 10240, nullptr, 1, nullptr, 0) != pdPASS) {
    running = false;
    snprintf(last_err, sizeof(last_err), "couldn't start");
  }
}

bool tlsActive() { return running && proven; }

bool tlsSet(bool on) {
  loadWant();
  Preferences p;
  if (!p.begin("hxtls", false)) return false;
  const bool ok = p.putBool("on", on);
  if (!on) { p.remove("crt"); p.remove("key"); }   // turning it off forgets the key; turning it on again makes a new one
  p.end();
  if (ok) want = on;
  return ok;
}

void writeTls(Print& out) {
  loadWant();
  out.printf("{\"on\":%s,\"running\":%s,\"ok\":%lu,\"failed\":%lu,\"fingerprint\":\"%s\",\"err\":\"",
             want ? "true" : "false", tlsActive() ? "true" : "false", (unsigned long)n_ok, (unsigned long)n_fail, tlsActive() ? fp : "");
  for (const char* e = last_err; *e; e++) if (*e != '"' && *e != '\\') out.print(*e);
  out.print("\"}");
}

// the certificate, so a phone or computer can trust it
uint32_t tlsClientIp(uint16_t port) {
  for (const Behind& b : behind) if (port && b.port == port) return b.ip;
  return 0;
}

const uint8_t* tlsCert(size_t& len) { len = tlsActive() ? der_len : 0; return tlsActive() ? der : nullptr; }

}  // namespace hx

#endif  // HOPTICS_M7
