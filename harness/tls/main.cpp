// The kits' HTTPS server on a PC: hx_tls.cpp as it is, over ESP-IDF's own web server and mbedTLS. test.py is the browser.
#include "hx_cpu.h"
#include "hx_log.h"
#include "hx_tls.h"
#include <Arduino.h>
#include <esp_http_server.h>
#include <stdarg.h>
#include <sys/random.h>
#include <unistd.h>

extern "C" void esp_fill_random(void *p, size_t n) { while (n) { const ssize_t k = getrandom(p, n, 0); p = (char *)p + k; n -= k; } }
namespace hxcpu { void boost(bool) {} }
namespace hxlog { void line(const char *f, ...) { va_list a; va_start(a, f); vprintf(f, a); va_end(a); puts(""); fflush(stdout); } }

static esp_err_t hello(httpd_req_t *r) { return httpd_resp_send(r, "hello", 5); }
static esp_err_t big(httpd_req_t *r) // a page of 200 KB
{
    static char b[4096];
    memset(b, 'x', sizeof(b));
    for (int i = 0; i < 50; i++)
        if (httpd_resp_send_chunk(r, b, sizeof(b)) != ESP_OK)
            return ESP_FAIL;
    return httpd_resp_send_chunk(r, nullptr, 0);
}
static esp_err_t sum(httpd_req_t *r) // an upload: the sum of its bytes
{
    char b[1024];
    unsigned long s = 0;
    for (size_t left = r->content_len; left;) {
        const int n = httpd_req_recv(r, b, left < sizeof(b) ? left : sizeof(b));
        if (n <= 0)
            return ESP_FAIL;
        for (int i = 0; i < n; i++)
            s += (unsigned char)b[i];
        left -= n;
    }
    snprintf(b, sizeof(b), "%lu", s);
    return httpd_resp_send(r, b, HTTPD_RESP_USE_STRLEN);
}
static esp_err_t stats(httpd_req_t *r)
{
    const hxtls::Stats s = hxtls::stats();
    char b[96];
    snprintf(b, sizeof(b), "%u %u %u", (unsigned)s.handshakes, (unsigned)s.failed, (unsigned)s.open);
    return httpd_resp_send(r, b, HTTPD_RESP_USE_STRLEN);
}
#ifdef HXTLS_WAITING
static esp_err_t waiting(httpd_req_t *r) // as in hx_web
{
    if (hxtls::waiting(r->handle, httpd_req_to_sockfd(r)))
        return ESP_OK;
    return httpd_resp_send_err(r, HTTPD_404_NOT_FOUND, nullptr);
}
#endif

int main(int, char **a)
{
    if (!hxtls::begin("hoptics-test"))
        return 1;
    httpd_config_t c = HTTPD_DEFAULT_CONFIG(); // the settings of hx_web's start()
    c.server_port = atoi(a[1]);
    c.ctrl_port = 32770;
    c.open_fn = [](httpd_handle_t h, int fd) -> esp_err_t { return (esp_err_t)hxtls::onOpen(h, fd); };
    c.max_open_sockets = 7;
    c.lru_purge_enable = true;
    c.recv_wait_timeout = 10;
    httpd_handle_t s = nullptr;
    if (httpd_start(&s, &c) != ESP_OK)
        return 2;
    const httpd_uri_t u[] = {{"/", HTTP_GET, hello, nullptr}, {"/big", HTTP_GET, big, nullptr}, {"/sum", HTTP_POST, sum, nullptr}, {"/stats", HTTP_GET, stats, nullptr},
#ifdef HXTLS_WAITING
                             {HXTLS_WAITING, HTTP_GET, waiting, nullptr},
#endif
    };
    for (const auto &x : u)
        httpd_register_uri_handler(s, &x);
    puts("READY");
    fflush(stdout);
    for (;;)
        pause();
}
