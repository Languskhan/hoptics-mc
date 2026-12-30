// Host stand-ins for the few Arduino and ESP-IDF calls HopticsLink.cpp makes. Tasks are threads here.
#pragma once
#include <chrono>
#include <cstdarg>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <mutex>
#include <new>
#include <string>
#include <thread>

inline uint32_t millis() {
  using namespace std::chrono;
  return (uint32_t)duration_cast<milliseconds>(steady_clock::now().time_since_epoch()).count();
}
inline size_t hx_strlcpy(char* d, const char* s, size_t n) {
  const size_t l = strlen(s);
  if (n) { const size_t c = l < n - 1 ? l : n - 1; memcpy(d, s, c); d[c] = 0; }
  return l;
}
#define strlcpy hx_strlcpy

class Print {
public:
  std::string s;
  void print(const char* t) { s += t; }
  void print(char c) { s += c; }
  void printf(const char* f, ...) {
    char b[1024];
    va_list a;
    va_start(a, f);
    vsnprintf(b, sizeof(b), f, a);
    va_end(a);
    s += b;
  }
};

struct portMUX_TYPE { std::mutex m; };
#define portMUX_INITIALIZER_UNLOCKED {}
#define portENTER_CRITICAL(x) (x)->m.lock()
#define portEXIT_CRITICAL(x) (x)->m.unlock()

typedef std::mutex* SemaphoreHandle_t;
#define portMAX_DELAY 0xFFFFFFFFu
inline SemaphoreHandle_t xSemaphoreCreateMutex() { return new std::mutex; }
inline void xSemaphoreTake(SemaphoreHandle_t m, uint32_t) { m->lock(); }
inline void xSemaphoreGive(SemaphoreHandle_t m) { m->unlock(); }
