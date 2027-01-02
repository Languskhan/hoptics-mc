// Hoptics Zero's start-up splash: one of four animations or your own picture, as picked in Settings, on the LCD from the
// moment Linux has it until Hoptics takes over (hoptics-splash.service). MIT licence, see LICENSE.
//   hoptics-splash                      show one. SIGTERM: finish the picture, leave it up and stop
//   hoptics-splash --power-on IN OUT [PIC]   a copy of the firmware's splash file with Hoptics' picture in it, or yours
//                                       from PIC (hoptics-logo)
// Exits with 1 when it can't show anything: the picture from power-on then stays up until Hoptics takes the screen.
#include "zero_splash_pick.h"
#include <algorithm>
#include <cerrno>
#include <csignal>
#include <cstdio>
#include <cstring>
#include <ctime>
#include <fcntl.h>
#include <linux/fb.h>
#include <string>
#include <sys/ioctl.h>
#include <sys/random.h>
#include <unistd.h>
#include <vector>

namespace
{
const std::string kDir = "/var/lib/hoptics-zero"; // Hoptics Zero's own folder
uint16_t gMine[hz::kSplashW * hz::kSplashH];   // your picture, when it's the one to show
constexpr float kFrame = 1 / 20.f, kLcdWait = 30, kGiveUp = 90; // seconds
volatile sig_atomic_t gStop = 0;

float now()
{
    timespec t{};
    clock_gettime(CLOCK_MONOTONIC, &t);
    return (float)((double)t.tv_sec + t.tv_nsec / 1e9);
}
void nap(float s)
{
    if (s <= 0)
        return;
    const timespec t{(time_t)s, (long)((s - (time_t)s) * 1e9f)};
    nanosleep(&t, nullptr); // (a signal ends it early)
}

struct Lcd {
    int fd = -1;
    size_t stride = 0;
    fb_var_screeninfo v{};
};
// the LCD: the 320x170 16-bit framebuffer. Not a TV's
bool openLcd(Lcd &o)
{
    for (int i = 0; i < 4; i++) {
        const int fd = open(("/dev/fb" + std::to_string(i)).c_str(), O_RDWR | O_CLOEXEC);
        if (fd < 0)
            continue;
        fb_fix_screeninfo f{};
        if (!ioctl(fd, FBIOGET_VSCREENINFO, &o.v) && !ioctl(fd, FBIOGET_FSCREENINFO, &f) && o.v.xres == hz::kSplashW &&
            o.v.yres == hz::kSplashH && o.v.bits_per_pixel == 16 && f.line_length >= hz::kSplashW * 2 && f.line_length <= 8192) {
            o.fd = fd, o.stride = f.line_length;
            return true;
        }
        close(fd);
    }
    return false;
}
// have the LCD show the framebuffer, even if the stock logo's program still has its own picture on it
bool takeLcd(Lcd &o)
{
    fb_var_screeninfo v = o.v;
    v.activate = FB_ACTIVATE_NOW | FB_ACTIVATE_FORCE | FB_ACTIVATE_KD_TEXT;
    return ioctl(o.fd, FBIOPUT_VSCREENINFO, &v) == 0;
}
bool show(const Lcd &o, int which, float t, float bar)
{
    static uint16_t drawn[hz::kSplashW * hz::kSplashH];
    const uint16_t *pic = which < hz::kSplashes ? drawn : gMine;
    if (pic == drawn)
        hz::splashFrame(which, t, bar, drawn);
    std::vector<uint8_t> out(o.stride * hz::kSplashH);
    for (int y = 0; y < hz::kSplashH; y++)
        memcpy(&out[y * o.stride], pic + y * hz::kSplashW, hz::kSplashW * 2);
    return pwrite(o.fd, out.data(), out.size(), 0) == (ssize_t)out.size();
}

int powerOn(const char *from, const char *to, const char *picture)
{
    if (picture && !hz::splashPicture(picture, gMine)) {
        fprintf(stderr, "%s isn't a splash picture\n", picture);
        return 1;
    }
    std::vector<uint8_t> b(1 << 20); // the stock one is 110669 bytes
    FILE *f = fopen(from, "rb");
    const size_t n = f ? fread(b.data(), 1, b.size(), f) : 0;
    if (f)
        fclose(f);
    if (n == b.size() || !hz::splashPowerOn(b.data(), n, picture ? gMine : nullptr)) {
        fprintf(stderr, "%s isn't laid out as the Cardputer Zero's own splash file: left alone\n", from);
        return 1;
    }
    FILE *o = fopen(to, "wb");
    const bool ok = o && fwrite(b.data(), 1, n, o) == n;
    if ((o && fclose(o)) || !ok) {
        fprintf(stderr, "can't write %s\n", to);
        return 1;
    }
    return 0;
}
} // namespace

int main(int argc, char **argv)
{
    if ((argc == 4 || argc == 5) && !strcmp(argv[1], "--power-on"))
        return powerOn(argv[2], argv[3], argc == 5 ? argv[4] : nullptr);
    if (argc != 1) {
        fprintf(stderr, "usage: hoptics-splash [--power-on IN OUT [PIC]]\n");
        return 2;
    }
    struct sigaction sa {};
    sa.sa_handler = [](int) { gStop = 1; };
    sigaction(SIGTERM, &sa, nullptr);
    sigaction(SIGINT, &sa, nullptr);

    unsigned pick = 0;
    if (getrandom(&pick, sizeof(pick), GRND_NONBLOCK) != (ssize_t)sizeof(pick)) { // too early for the kernel's: the clock's end digits
        timespec t{};
        clock_gettime(CLOCK_MONOTONIC, &t);
        pick = (unsigned)(t.tv_nsec / 1000);
    }
    const int want = hz::splashPick(kDir);
    const bool mine = want >= hz::kPickMine && hz::splashPicture(kDir + hz::kPictureFile, gMine); // (gone: any animation)
    int which = (int)(pick % (unsigned)(hz::kSplashes + (mine ? 1 : 0)));
    if (want > hz::kPickAny && (want < hz::kPickMine || (mine && want == hz::kPickMine)))
        which = want - 1;

    Lcd lcd;
    const float from = now(); // its driver loads a few seconds into the start-up
    while (!openLcd(lcd)) {
        if (gStop) {
            fprintf(stderr, "stopped before the screen could be opened: %s\n", strerror(errno));
            return 0;
        }
        if (now() - from > kLcdWait) {
            fprintf(stderr, "no 320x170 screen came up\n");
            return 1;
        }
        nap(.05f);
    }
    static const char *const name[hz::kSplashes + 1] = {"Signal", "First hop", "Waterfall", "Ridgeline", "My picture"};
    const float t0 = now();
    float taken = -1;
    int frames = 0;
    for (float t = 0; !gStop && t < kGiveUp; t = now() - t0) {
        if (taken < 0 || t - taken >= 1) { // again each second: whoever lets go of the LCD last may leave it dark
            if (!takeLcd(lcd) && taken < 0) {
                fprintf(stderr, "can't take the screen: %s\n", strerror(errno));
                return 1;
            }
            taken = t;
        }
        // how long a start usually takes is all there is to go by: the bar waits near its end until Hoptics is there
        if (!show(lcd, which, t, std::min(.94f, t / 9))) {
            fprintf(stderr, "can't draw on the screen: %s\n", strerror(errno));
            return 1;
        }
        frames++;
        nap(t + kFrame - (now() - t0));
    }
    const float t = now() - t0;
    show(lcd, which, std::max(t, hz::kSplashDone), 1);
    printf("%s: %d frames in %.1f s\n", name[which], frames, (double)t);
    return 0;
}
