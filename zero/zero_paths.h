// Hoptics Zero: where its helpers live. The .deb puts them in /usr/lib/hoptics-zero (packages must stay out of
// /usr/local); install.sh and the one-line install use /usr/local/lib/hoptics-zero. Both are root's own folders, and
// only one is ever there: the .deb takes a script install out, and install.sh refuses to run over the .deb. MIT licence.
//
// The CardputerZero Store's package (zero/store) is a third home, /usr/lib/hoptics: there Hoptics is an ordinary app that
// the home screen runs as the Zero's own user, with no services and no root helper. storeApp() says so.
#pragma once
#include <string>
#include <unistd.h>

namespace hz
{
inline bool storeApp()
{
    static const bool on = [] { // by where this program itself is, so another edition's files can't confuse it
        char b[256];
        const ssize_t n = readlink("/proc/self/exe", b, sizeof(b));
        return n > 0 && std::string(b, (size_t)n) == "/usr/lib/hoptics/hoptics-zero";
    }();
    return on;
}
inline const std::string &libDir()
{
    static const std::string d = storeApp() ? "/usr/lib/hoptics"
                                 : access("/usr/lib/hoptics-zero/hoptics-update.sh", F_OK) == 0
                                     ? "/usr/lib/hoptics-zero"
                                     : "/usr/local/lib/hoptics-zero";
    return d;
}
} // namespace hz
