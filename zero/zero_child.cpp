// Hoptics Zero: helper programs (zero_child.h). MIT licence, see LICENSE.
#include "zero_child.h"
#include <algorithm>
#include <csignal>
#include <fcntl.h>
#include <spawn.h>
#include <sys/wait.h>
#include <unistd.h>

namespace hz
{
bool childStart(const std::vector<std::string> &argv, int &pid, int &fd)
{
    int p[2];
    if (argv.empty() || pipe2(p, O_CLOEXEC) != 0)
        return false;
    fcntl(p[0], F_SETFL, O_NONBLOCK); // our end only: a program that finds its own output "full" drops the rest of it
    std::vector<char *> a;
    for (auto &s : argv)
        a.push_back(const_cast<char *>(s.c_str()));
    a.push_back(nullptr);
    posix_spawn_file_actions_t fa;
    posix_spawn_file_actions_init(&fa);
    posix_spawn_file_actions_adddup2(&fa, p[1], 1);
    posix_spawn_file_actions_adddup2(&fa, p[1], 2);
    posix_spawn_file_actions_addopen(&fa, 0, "/dev/null", O_RDONLY, 0);
    char *envp[] = {const_cast<char *>("PATH=/usr/local/bin:/usr/bin:/bin"), const_cast<char *>("LC_ALL=C.UTF-8"), nullptr};
    pid_t id;
    const int rc = posix_spawnp(&id, a[0], &fa, nullptr, a.data(), envp);
    posix_spawn_file_actions_destroy(&fa);
    ::close(p[1]);
    if (rc != 0) {
        ::close(p[0]);
        return false;
    }
    pid = id, fd = p[0];
    return true;
}

static void take(int fd, std::string &out, size_t cap, bool newest)
{
    char b[4096];
    for (ssize_t n; fd >= 0 && (n = read(fd, b, sizeof(b))) > 0;)
        if (out.size() < cap)
            out.append(b, std::min((size_t)n, cap - out.size()));
        else if (newest)
            out = out.substr(out.size() / 2) + std::string(b, (size_t)n);
}

bool childReap(int &pid, int &fd, std::string &out, size_t cap, int &status, bool newest)
{
    if (pid < 0)
        return false;
    take(fd, out, cap, newest);
    if (waitpid(pid, &status, WNOHANG) != pid)
        return false;
    take(fd, out, cap, newest);
    if (fd >= 0)
        ::close(fd);
    fd = pid = -1;
    return true;
}

void childStop(int &pid, int &fd)
{
    if (pid > 0) {
        kill(pid, SIGKILL);
        waitpid(pid, nullptr, 0);
    }
    if (fd >= 0)
        ::close(fd);
    pid = fd = -1;
}
} // namespace hz
