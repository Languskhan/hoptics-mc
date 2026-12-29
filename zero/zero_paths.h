// Hoptics Zero: where its helpers live. The .deb puts them in /usr/lib/hoptics-zero (packages must stay out of
// /usr/local); install.sh and the one-line install use /usr/local/lib/hoptics-zero. Both are root's own folders, and
// only one is ever there: the .deb takes a script install out, and install.sh refuses to run over the .deb. MIT licence.
#pragma once
#include <string>
#include <unistd.h>

namespace hz
{
inline const std::string &libDir()
{
    static const std::string d = access("/usr/lib/hoptics-zero/hoptics-update.sh", F_OK) == 0
                                     ? "/usr/lib/hoptics-zero"
                                     : "/usr/local/lib/hoptics-zero";
    return d;
}
} // namespace hz
