// Hoptics Radio: MeshCore's file API (the ESP32 style: fs.open(path, "r" / "w", create)) on a Linux folder.
// Every path MeshCore asks for is checked: it must start with '/', use only letters, digits, '.', '_' and '-' in
// each part, and never "." or ".."; anything else is refused, so nothing outside the data folder can be reached.
// Writes go to a temporary file that replaces the real one on close (fsync, then rename), so a power cut never
// leaves a half-written identity, prefs or contacts file. Files are private to the radio's user (0600).
// MIT licence, see LICENSE.
#pragma once
#include "shim/Arduino.h"
#include <string>

namespace hr
{

// true if MeshCore path p (like "/contacts3" or "/bl/0a1b") is safe; out gets "<root><p>"
bool safePath(const std::string &root, const char *p, std::string &out);

class File : public Stream
{
  public:
    File() = default;
    ~File() { close(); }
    File(const File &) = delete;
    File &operator=(const File &) = delete;
    File(File &&o) noexcept { take(o); }
    File &operator=(File &&o) noexcept
    {
        if (this != &o) {
            close();
            take(o);
        }
        return *this;
    }
    explicit operator bool() const { return fd >= 0 || dir != nullptr; }

    size_t write(uint8_t c) override { return write(&c, 1); }
    size_t write(const uint8_t *p, size_t n) override;
    using Print::write;
    int available() override;
    int read() override;
    int peek() override;
    int read(uint8_t *p, size_t n);
    size_t readBytes(uint8_t *p, size_t n) override { int k = read(p, n); return k < 0 ? 0 : (size_t)k; }
    bool seek(uint32_t pos);
    size_t size() const;
    size_t position() const;
    const char *name() const { return nm.c_str(); }
    bool isDirectory() const { return dir != nullptr; }
    File openNextFile();
    void close();

  private:
    friend class LinuxFS;
    int fd = -1;
    void *dir = nullptr;    // DIR*
    std::string nm;         // the name MeshCore gave (directory entries: just the entry's name)
    std::string path;       // the real path
    std::string tmp;        // for a file opened to write: the temporary file renamed over path on close
    bool failed = false;    // a write failed: the temporary is thrown away instead of replacing the file
    void take(File &o);
};

class LinuxFS
{
  public:
    // root: an existing folder only the radio's user can write; created (0700) if missing
    bool begin(const std::string &root);
    File open(const char *path, const char *mode = "r", bool create = false);
    bool exists(const char *path);
    bool remove(const char *path);
    bool mkdir(const char *path);
    bool format(); // removes every file MeshCore stored (identity, prefs, contacts, channels, blobs)
    const std::string &rootDir() const { return root; }

  private:
    std::string root;
};

} // namespace hr

// MeshCore's code names its file system FILESYSTEM and its file File
#define FILESYSTEM hr::LinuxFS
using File = hr::File;
