// Browser demo only: WebAssembly here runs on one thread, so the standard library has no std::mutex. The code shared
// with the firmware still names one; these do nothing, which is right with a single thread. MIT licence.
#pragma once
#include <mutex>
#include <thread>
#if !defined(_LIBCPP_HAS_THREADS) || !_LIBCPP_HAS_THREADS
namespace std
{
inline namespace __1
{
struct mutex {
    void lock() {}
    void unlock() {}
    bool try_lock() { return true; }
};
} // namespace __1
} // namespace std
#endif
