#pragma once
#include <Arduino.h>
#include <map>
class Preferences {   // one store, kept for the whole run like the node's flash
public:
  static std::map<std::string, std::string>& store() { static std::map<std::string, std::string> m; return m; }
  static std::mutex& mu() { static std::mutex m; return m; }
  bool begin(const char*, bool) { return true; }
  void end() {}
  size_t putBytes(const char* k, const void* d, size_t n) {
    std::lock_guard<std::mutex> l(mu());
    store()[k].assign((const char*)d, n);
    return n;
  }
  size_t getBytes(const char* k, void* d, size_t n) {
    std::lock_guard<std::mutex> l(mu());
    auto i = store().find(k);
    if (i == store().end() || i->second.size() > n) return 0;
    memcpy(d, i->second.data(), i->second.size());
    return i->second.size();
  }
};
