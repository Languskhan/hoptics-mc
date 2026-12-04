// Hoptics Zero: the LoRa cap's GPS (NMEA on the EXT UART, /dev/serial0). Finds the baud rate by itself, reads
// RMC and GGA sentences (checksums checked), never writes to the GPS. MIT licence, see LICENSE.
#pragma once
#include <cstddef>
#include <cstdint>
#include <string>

namespace hz
{

struct GpsState {
    bool present = false; // NMEA seen
    bool fix = false;
    int32_t lat = 0, lon = 0; // degrees * 1e6
    int sats = -1;
    uint32_t fixAt = 0; // monotonic ms of the last fix
};

class Gps
{
  public:
    explicit Gps(std::string dev) : path(std::move(dev)) {}
    ~Gps();
    void poll(uint32_t ms);
    int fd() const { return fd_; }
    const GpsState &state() const { return st; }
    // one NMEA line (no CR/LF); true when it was a valid sentence. Public for tests.
    bool line(const char *s, size_t n, uint32_t ms);

  private:
    std::string path;
    int fd_ = -1, baudI = 0;
    uint32_t openAt = 0, tryAt = 0, goodAt = 0;
    std::string buf;
    GpsState st;
};

} // namespace hz
