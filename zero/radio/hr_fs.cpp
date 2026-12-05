// Hoptics Radio: MeshCore's file API on a Linux folder (see hr_fs.h). MIT licence, see LICENSE.
#include "hr_fs.h"
#include <cerrno>
#include <dirent.h>
#include <fcntl.h>
#include <sys/stat.h>
#include <unistd.h>

namespace hr
{

static bool okChar(char c)
{
    return (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9') || c == '.' || c == '_' || c == '-';
}

bool safePath(const std::string &root, const char *p, std::string &out)
{
    if (!p || root.empty())
        return false;
    size_t n = strnlen(p, 201);
    if (n > 200)
        return false;
    if (n == 0 || (n == 1 && p[0] == '/')) { // the data folder itself
        out = root;
        return true;
    }
    if (p[0] != '/')
        return false;
    size_t i = 1;
    while (i < n) {
        size_t j = i;
        while (j < n && p[j] != '/') {
            if (!okChar(p[j]))
                return false;
            j++;
        }
        size_t len = j - i;
        if (len == 0 || len > 64) // "//" or an over-long part
            return false;
        if ((len == 1 && p[i] == '.') || (len == 2 && p[i] == '.' && p[i + 1] == '.'))
            return false;
        i = j + 1;
        if (j == n - 1) // a trailing '/': fine, it names a folder
            break;
    }
    out = root + std::string(p, n);
    while (out.size() > root.size() + 1 && out.back() == '/')
        out.pop_back();
    return true;
}

void File::take(File &o)
{
    fd = o.fd;
    dir = o.dir;
    nm = std::move(o.nm);
    path = std::move(o.path);
    tmp = std::move(o.tmp);
    failed = o.failed;
    o.fd = -1;
    o.dir = nullptr;
    o.tmp.clear();
    o.failed = false;
}

size_t File::write(const uint8_t *p, size_t n)
{
    if (fd < 0 || tmp.empty() || !p) { // only a file opened to write takes bytes
        return 0;
    }
    size_t done = 0;
    while (done < n) {
        ssize_t k = ::write(fd, p + done, n - done);
        if (k < 0 && errno == EINTR)
            continue;
        if (k <= 0) {
            failed = true;
            break;
        }
        done += (size_t)k;
    }
    return done;
}

int File::read(uint8_t *p, size_t n)
{
    if (fd < 0 || !p)
        return -1;
    size_t done = 0;
    while (done < n) {
        ssize_t k = ::read(fd, p + done, n - done);
        if (k < 0 && errno == EINTR)
            continue;
        if (k <= 0)
            break;
        done += (size_t)k;
    }
    return (int)done;
}

int File::read()
{
    uint8_t c;
    return read(&c, 1) == 1 ? c : -1;
}

int File::peek()
{
    if (fd < 0)
        return -1;
    off_t at = lseek(fd, 0, SEEK_CUR);
    int c = read();
    if (at >= 0)
        lseek(fd, at, SEEK_SET);
    return c;
}

int File::available()
{
    if (fd < 0)
        return 0;
    struct stat st;
    off_t at = lseek(fd, 0, SEEK_CUR);
    if (at < 0 || fstat(fd, &st) != 0 || st.st_size < at)
        return 0;
    off_t left = st.st_size - at;
    return left > 0x7fffffff ? 0x7fffffff : (int)left;
}

bool File::seek(uint32_t pos) { return fd >= 0 && lseek(fd, (off_t)pos, SEEK_SET) == (off_t)pos; }

size_t File::size() const
{
    struct stat st;
    if (fd < 0 || fstat(fd, &st) != 0 || st.st_size < 0)
        return 0;
    return (size_t)st.st_size;
}

size_t File::position() const
{
    if (fd < 0)
        return 0;
    off_t at = lseek(fd, 0, SEEK_CUR);
    return at < 0 ? 0 : (size_t)at;
}

File File::openNextFile()
{
    File f;
    if (!dir)
        return f;
    struct dirent *e;
    while ((e = readdir((DIR *)dir)) != nullptr) {
        if (e->d_name[0] == '.') // ".", "..", and our own ".tmp" files
            continue;
        std::string full = path + "/" + e->d_name;
        struct stat st;
        if (lstat(full.c_str(), &st) != 0)
            continue;
        if (S_ISDIR(st.st_mode)) {
            DIR *d = opendir(full.c_str());
            if (!d)
                continue;
            f.dir = d;
        } else if (S_ISREG(st.st_mode)) {
            int k = ::open(full.c_str(), O_RDONLY | O_CLOEXEC | O_NOFOLLOW);
            if (k < 0)
                continue;
            f.fd = k;
        } else {
            continue; // links and devices are never listed
        }
        f.nm = e->d_name;
        f.path = full;
        return f;
    }
    return f;
}

void File::close()
{
    if (dir) {
        closedir((DIR *)dir);
        dir = nullptr;
    }
    if (fd < 0)
        return;
    if (!tmp.empty()) {
        bool ok = !failed && fsync(fd) == 0;
        ::close(fd);
        fd = -1;
        if (ok && rename(tmp.c_str(), path.c_str()) == 0) {
            // make the rename itself last across a power cut
            std::string folder = path.substr(0, path.find_last_of('/'));
            int d = ::open(folder.empty() ? "/" : folder.c_str(), O_RDONLY | O_DIRECTORY | O_CLOEXEC);
            if (d >= 0) {
                fsync(d);
                ::close(d);
            }
        } else {
            unlink(tmp.c_str());
            fprintf(stderr, "[radio] couldn't save %s\n", nm.c_str());
        }
        tmp.clear();
        failed = false;
        return;
    }
    ::close(fd);
    fd = -1;
}

bool LinuxFS::begin(const std::string &r)
{
    if (r.empty() || r[0] != '/')
        return false;
    root = r;
    while (root.size() > 1 && root.back() == '/')
        root.pop_back();
    if (::mkdir(root.c_str(), 0700) != 0 && errno != EEXIST)
        return false;
    struct stat st;
    if (lstat(root.c_str(), &st) != 0 || !S_ISDIR(st.st_mode))
        return false;
    if (st.st_uid != geteuid() || (st.st_mode & 0077) != 0) {
        // the folder holds the radio's private key: refuse one that others could read or swap files in
        fprintf(stderr, "[radio] %s must be owned by this user and private (chmod 700)\n", root.c_str());
        return false;
    }
    // throw away temporaries a power cut left behind
    DIR *d = opendir(root.c_str());
    if (d) {
        struct dirent *e;
        while ((e = readdir(d)) != nullptr)
            if (strncmp(e->d_name, ".tmp-", 5) == 0)
                unlinkat(dirfd(d), e->d_name, 0);
        closedir(d);
    }
    return true;
}

File LinuxFS::open(const char *p, const char *mode, bool create)
{
    (void)create;
    File f;
    std::string full;
    if (!mode || !safePath(root, p, full))
        return f;
    f.nm = p;
    f.path = full;
    if (mode[0] == 'w') {
        if (full == root)
            return f; // the folder itself is never a file
        // like SPIFFS, where "/identity/_main.id" needs no folder made first: make the missing folders (0700)
        for (size_t at = root.size() + 1; (at = full.find('/', at)) != std::string::npos; at++) {
            std::string part = full.substr(0, at);
            if (::mkdir(part.c_str(), 0700) != 0 && errno != EEXIST)
                return f;
            struct stat ps;
            if (lstat(part.c_str(), &ps) != 0 || !S_ISDIR(ps.st_mode))
                return f; // a file or a link where a folder should be: refuse
        }
        size_t slash = full.find_last_of('/');
        f.tmp = full.substr(0, slash + 1) + ".tmp-" + full.substr(slash + 1);
        int k = ::open(f.tmp.c_str(), O_WRONLY | O_CREAT | O_TRUNC | O_CLOEXEC | O_NOFOLLOW, 0600);
        if (k < 0) {
            f.tmp.clear();
            return f;
        }
        f.fd = k;
        return f;
    }
    struct stat st;
    if (lstat(full.c_str(), &st) != 0)
        return f;
    if (S_ISDIR(st.st_mode)) {
        DIR *d = opendir(full.c_str());
        if (d)
            f.dir = d;
        return f;
    }
    if (!S_ISREG(st.st_mode))
        return f;
    int k = ::open(full.c_str(), O_RDONLY | O_CLOEXEC | O_NOFOLLOW);
    if (k >= 0)
        f.fd = k;
    return f;
}

bool LinuxFS::exists(const char *p)
{
    std::string full;
    struct stat st;
    return safePath(root, p, full) && lstat(full.c_str(), &st) == 0 && (S_ISREG(st.st_mode) || S_ISDIR(st.st_mode));
}

bool LinuxFS::remove(const char *p)
{
    std::string full;
    if (!safePath(root, p, full) || full == root)
        return false;
    return unlink(full.c_str()) == 0;
}

bool LinuxFS::mkdir(const char *p)
{
    std::string full;
    if (!safePath(root, p, full))
        return false;
    return ::mkdir(full.c_str(), 0700) == 0 || errno == EEXIST;
}

static bool clearDir(const std::string &dirPath, int depth)
{
    DIR *d = opendir(dirPath.c_str());
    if (!d)
        return false;
    bool ok = true;
    struct dirent *e;
    while ((e = readdir(d)) != nullptr) {
        if (!strcmp(e->d_name, ".") || !strcmp(e->d_name, ".."))
            continue;
        std::string full = dirPath + "/" + e->d_name;
        struct stat st;
        if (lstat(full.c_str(), &st) != 0)
            continue;
        if (S_ISDIR(st.st_mode)) {
            if (depth < 3)
                ok = clearDir(full, depth + 1) && rmdir(full.c_str()) == 0 && ok;
        } else if (unlink(full.c_str()) != 0) {
            ok = false;
        }
    }
    closedir(d);
    return ok;
}

bool LinuxFS::format() { return !root.empty() && clearDir(root, 0); }

} // namespace hr
