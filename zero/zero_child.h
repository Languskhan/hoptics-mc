// Hoptics Zero: helper programs (the camera, esptool, the alerts and Reach helpers): started without a shell, their
// output read without waiting. MIT licence, see LICENSE.
#pragma once
#include <string>
#include <vector>

namespace hz
{
// false: it couldn't be started. fd: its output (non-blocking)
bool childStart(const std::vector<std::string> &argv, int &pid, int &fd);
// reads what there is into out (at most cap; newest: past that the oldest half gives way). true: it ended, status set,
// fd closed
bool childReap(int &pid, int &fd, std::string &out, size_t cap, int &status, bool newest = false);
void childStop(int &pid, int &fd); // ends it now
} // namespace hz
