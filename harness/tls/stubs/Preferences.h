#pragma once
#include <map>
#include <string>
struct Preferences { // NVS, for as long as the test runs
    static std::map<std::string, std::string> &all() { static std::map<std::string, std::string> m; return m; }
    bool begin(const char *, bool) { return true; }
    void end() {}
    void clear() { all().clear(); }
    size_t putBytes(const char *k, const void *p, size_t n) { all()[k].assign((const char *)p, n); return n; }
    size_t getBytes(const char *k, void *p, size_t n)
    {
        const std::string &v = all()[k];
        if (v.size() > n)
            return 0;
        memcpy(p, v.data(), v.size());
        return v.size();
    }
};
