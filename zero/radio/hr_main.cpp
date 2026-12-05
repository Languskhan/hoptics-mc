// Hoptics Radio: MeshCore's companion radio, running on the Cardputer Zero's Linux and driving the Cap LoRa-1262
// directly. It is MeshCore's own companion code (examples/companion_radio, MIT) with a Linux platform layer:
// hr_hal (SPI and GPIO), hr_cap (cap power, antenna switch), hr_fs (storage), hr_tcp (the companion link on
// 127.0.0.1). Hoptics Zero talks to it exactly as it talks to any MeshCore companion.
//
//   hoptics-radio [--data DIR] [--port N] [--spi DEV] [--gpiochip DEV]          the cap (the default)
//   hoptics-radio --sim-port N --sim-peer N[,N...] [--data DIR] [--port N]      simulation build: a pretend radio
//
// MIT licence, see LICENSE.
#include "target.h"
#include "hr_fs.h"
#include "hr_tcp.h"
#include <MyMesh.h>
#include <helpers/ArduinoHelpers.h>
#include <helpers/SimpleMeshTables.h>
#include <csignal>
#include <poll.h>
#include <string>
#include <vector>
#ifndef HR_SIM
#include "hr_cap.h"
#include "hr_hal.h"
#endif

#ifndef HR_VERSION
#define HR_VERSION "1.0"
#endif

// the objects MeshCore's companion code expects to find
hr::ZeroBoard board;
hr::SystemClock rtc_clock;
SensorManager sensors;
#ifdef HR_SIM
hr::SimRadio radio_driver;
#else
static hr::LinuxHal hal;
static Module radioModule(&hal, RADIOLIB_NC, 23, 26, 22); // cs (spidev drives it), DIO1, RESET, BUSY
static CustomSX1262 radioChip(&radioModule);
CustomSX1262Wrapper radio_driver(radioChip, board);
static hr::Cap cap;
#endif
static hr::LinuxFS dataFs;
static DataStore store(dataFs, rtc_clock);
static StdRNG fast_rng; // MeshCore's random() calls, which the shim serves from the kernel
static SimpleMeshTables tables;
MyMesh the_mesh(radio_driver, fast_rng, rtc_clock, tables, store);
static hr::TcpInterface companionLink;

static volatile sig_atomic_t stopNow = 0;
static void onSignal(int) { stopNow = 1; }

bool radio_init()
{
#ifdef HR_SIM
    return true; // opened in main(), before this
#else
    if (!radioChip.std_init(nullptr))
        return false;
    return true;
#endif
}

mesh::LocalIdentity radio_new_identity()
{
    hr::KernelRNG rng;
    return mesh::LocalIdentity(&rng);
}

static bool parsePort(const char *s, uint16_t &out)
{
    if (!s || !*s)
        return false;
    char *end = nullptr;
    long v = strtol(s, &end, 10);
    if (*end || v < 1 || v > 65535)
        return false;
    out = (uint16_t)v;
    return true;
}

static void usage()
{
    fprintf(stderr, "hoptics-radio %s: MeshCore companion radio for the Cap LoRa-1262\n"
                    "  --data DIR      where the identity, settings and contacts live (default /var/lib/hoptics-radio)\n"
                    "  --port N        companion link on 127.0.0.1 (default 5000)\n"
#ifdef HR_SIM
                    "  --sim-port N    this pretend radio's UDP port   --sim-peer N[,N]  the others' ports\n"
#else
                    "  --spi DEV       default /dev/spidev0.1   --gpiochip DEV  default /dev/gpiochip0\n"
#endif
                    , HR_VERSION);
}

int main(int argc, char **argv)
{
    std::string dataDir = "/var/lib/hoptics-radio", spiDev = "/dev/spidev0.1", chip = "/dev/gpiochip0";
    uint16_t port = 5000, simPort = 0;
    std::vector<uint16_t> peers;
    for (int i = 1; i < argc; i++) {
        std::string a = argv[i];
        const char *v = (i + 1 < argc) ? argv[i + 1] : nullptr;
        if (a == "--data" && v) {
            dataDir = v;
            i++;
        } else if (a == "--port" && v && parsePort(v, port)) {
            i++;
        } else if (a == "--spi" && v) {
            spiDev = v;
            i++;
        } else if (a == "--gpiochip" && v) {
            chip = v;
            i++;
        } else if (a == "--sim-port" && v && parsePort(v, simPort)) {
            i++;
        } else if (a == "--sim-peer" && v) {
            std::string s = v;
            size_t at = 0;
            while (at <= s.size()) {
                size_t c = s.find(',', at);
                std::string one = s.substr(at, c == std::string::npos ? std::string::npos : c - at);
                uint16_t p;
                if (!parsePort(one.c_str(), p)) {
                    usage();
                    return 2;
                }
                peers.push_back(p);
                if (c == std::string::npos)
                    break;
                at = c + 1;
            }
            i++;
        } else if (a == "--version") {
            printf("%s\n", HR_VERSION);
            return 0;
        } else {
            usage();
            return 2;
        }
    }
    signal(SIGPIPE, SIG_IGN);
    struct sigaction sa;
    memset(&sa, 0, sizeof sa);
    sa.sa_handler = onSignal;
    sigaction(SIGTERM, &sa, nullptr);
    sigaction(SIGINT, &sa, nullptr);

    if (!dataFs.begin(dataDir)) {
        fprintf(stderr, "[radio] can't use %s for the radio's data\n", dataDir.c_str());
        return 1;
    }
    std::string err;
#ifdef HR_SIM
    if (!simPort || !radio_driver.open(simPort, peers, err)) {
        fprintf(stderr, "[radio] simulation: %s\n", simPort ? err.c_str() : "--sim-port is needed");
        return 1;
    }
#else
    std::string note;
    if (!cap.enable(hr::Cap::Config(), note)) {
        fprintf(stderr, "[radio] %s\n", note.c_str());
        return 1;
    }
    if (!note.empty())
        fprintf(stderr, "[radio] %s\n", note.c_str());
    hr::CapPins pins;
    if (!hal.open(spiDev, chip, pins, 1000000, err)) {
        fprintf(stderr, "[radio] %s\n", err.c_str());
        cap.restore();
        return 1;
    }
    if (!radio_init()) {
        fprintf(stderr, "[radio] the cap's radio didn't answer: is the Cap LoRa-1262 fitted (power off first) with its antenna on?\n");
        hal.close();
        cap.restore();
        return 1;
    }
    radio_driver.begin();
#endif
    if (!companionLink.begin(port, err)) {
        fprintf(stderr, "[radio] %s\n", err.c_str());
        return 1;
    }
    {
        uint32_t seed;
        hr_random_bytes((uint8_t *)&seed, sizeof seed);
        fast_rng.begin((long)seed);
    }
    store.begin();
    the_mesh.begin();
    the_mesh.setBLEPin(0);
    the_mesh.startInterface(companionLink);
    sensors.begin();
    fprintf(stderr, "[radio] hoptics-radio %s up: companion link on 127.0.0.1:%u, data in %s\n", HR_VERSION, (unsigned)port,
            dataDir.c_str());

    while (!stopNow && !board.restartRequested) {
        struct pollfd p[4];
        int n = 0;
        p[n++] = {companionLink.listenFd(), POLLIN, 0};
        if (companionLink.clientFd() >= 0)
            p[n++] = {companionLink.clientFd(),
                      (short)((companionLink.readyToRead() ? POLLIN : 0) | (companionLink.wantsWrite() ? POLLOUT : 0)), 0};
#ifdef HR_SIM
        p[n++] = {radio_driver.fd(), POLLIN, 0};
#else
        if (hal.irqFd() >= 0)
            p[n++] = {hal.irqFd(), POLLIN, 0};
#endif
        // short sleeps while MeshCore has timed work (retries, sends in progress), longer when idle
        poll(p, n, (the_mesh.hasPendingWork() || companionLink.framesWaiting()) ? 2 : 20);
#ifndef HR_SIM
        hal.pump();
#endif
        the_mesh.loop();
        companionLink.loop();
        sensors.loop();
        rtc_clock.tick();
        board.loop();
    }
    fprintf(stderr, "[radio] stopping%s\n", board.restartRequested ? " (restart asked for)" : "");
    companionLink.stop();
#ifndef HR_SIM
    radio_driver.powerOff();
    hal.close();
    cap.restore();
#endif
    // a restart the app asked for exits non-zero, so systemd's Restart=on-failure brings the radio back
    return board.restartRequested ? 3 : 0;
}
