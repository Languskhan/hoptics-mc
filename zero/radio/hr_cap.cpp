// Hoptics Radio: cap power and antenna switch (see hr_cap.h). MIT licence, see LICENSE.
#include "hr_cap.h"
#include <cerrno>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <ctime>
#include <fcntl.h>
#include <linux/i2c-dev.h>
#include <linux/i2c.h>
#include <sys/ioctl.h>
#include <unistd.h>

namespace hr
{

static bool readInt(const std::string &path, int &v)
{
    int fd = open(path.c_str(), O_RDONLY | O_CLOEXEC);
    if (fd < 0)
        return false;
    char b[16] = {0};
    ssize_t n = read(fd, b, sizeof b - 1);
    close(fd);
    if (n <= 0)
        return false;
    char *end = nullptr;
    long x = strtol(b, &end, 10);
    if (end == b || x < 0 || x > 1000000)
        return false;
    v = (int)x;
    return true;
}

static bool writeInt(const std::string &path, int v)
{
    int fd = open(path.c_str(), O_WRONLY | O_CLOEXEC);
    if (fd < 0)
        return false;
    char b[16];
    int n = snprintf(b, sizeof b, "%d", v);
    bool ok = n > 0 && write(fd, b, (size_t)n) == n;
    close(fd);
    return ok;
}

static bool i2cRead(int fd, int addr, unsigned char reg, unsigned char &val)
{
    struct i2c_msg m[2];
    m[0] = {(__u16)addr, 0, 1, &reg};
    m[1] = {(__u16)addr, I2C_M_RD, 1, &val};
    struct i2c_rdwr_ioctl_data d = {m, 2};
    return ioctl(fd, I2C_RDWR, &d) == 2;
}

static bool i2cWrite(int fd, int addr, unsigned char reg, unsigned char val)
{
    unsigned char b[2] = {reg, val};
    struct i2c_msg m = {(__u16)addr, 0, 2, b};
    struct i2c_rdwr_ioctl_data d = {&m, 1};
    return ioctl(fd, I2C_RDWR, &d) == 1;
}

static const unsigned char kRegs[3] = {0x03, 0x05, 0x07}; // direction, output, high-Z
static const unsigned char kP0 = 0x01;

bool Cap::enable(const Config &cfg, std::string &note)
{
    restore();
    c = cfg;
    note.clear();
    int v = 0;
    if (!readInt(c.powerPath, v)) {
        note = errno == ENOENT ? "no cap power switch (" + c.powerPath + "): this needs a Cardputer Zero on M5Stack's Linux"
                               : c.powerPath + ": " + strerror(errno);
        return false;
    }
    prevPower = v;
    if (v == 0) {
        if (!writeInt(c.powerPath, 1)) {
            note = c.powerPath + ": can't switch the cap's power on (" + strerror(errno) + ")";
            return false;
        }
        powered = true;
        struct timespec ts = {0, 150 * 1000000L}; // let the cap's supply settle
        nanosleep(&ts, nullptr);
    }
    int fd = open(c.i2cDev.c_str(), O_RDWR | O_CLOEXEC);
    if (fd < 0) {
        note = "antenna switch: " + c.i2cDev + ": " + strerror(errno);
        return true;
    }
    bool ok = true;
    for (int i = 0; i < 3 && ok; i++)
        ok = i2cRead(fd, c.expanderAddr, kRegs[i], saved[i]);
    if (!ok) {
        close(fd);
        note = "antenna switch: no expander at 0x43 (an older cap has none)";
        return true;
    }
    // set the level first, then drive it, then make it an output: P0 never glitches low
    ok = i2cWrite(fd, c.expanderAddr, 0x05, (unsigned char)(saved[1] | kP0)) &&
         i2cWrite(fd, c.expanderAddr, 0x07, (unsigned char)(saved[2] & ~kP0)) &&
         i2cWrite(fd, c.expanderAddr, 0x03, (unsigned char)(saved[0] | kP0));
    unsigned char check = 0;
    if (ok && i2cRead(fd, c.expanderAddr, 0x05, check) && (check & kP0))
        expanderSet = true;
    else
        note = "antenna switch: couldn't set P0 on the expander";
    close(fd);
    return true;
}

void Cap::restore()
{
    if (expanderSet) {
        int fd = open(c.i2cDev.c_str(), O_RDWR | O_CLOEXEC);
        if (fd >= 0) {
            // put back only P0, in each register, keeping whatever else changed meanwhile
            for (int i = 2; i >= 0; i--) { // high-Z, output, direction: the reverse order
                unsigned char now = 0;
                if (i2cRead(fd, c.expanderAddr, kRegs[i], now))
                    i2cWrite(fd, c.expanderAddr, kRegs[i], (unsigned char)((now & ~kP0) | (saved[i] & kP0)));
            }
            close(fd);
        }
        expanderSet = false;
    }
    if (powered) {
        writeInt(c.powerPath, prevPower < 0 ? 0 : prevPower);
        powered = false;
    }
}

} // namespace hr
