#pragma once
#include <atomic>
#include <chrono>
#include <cmath>

namespace mp
{
template <class T> inline T jlimit (T lo, T hi, T v) { return v < lo ? lo : (hi < v ? hi : v); }
inline double knobToHz (double v) { return v <= 0.0 ? 0.0 : 20.0 * std::pow (1000.0, v / 100.0); }
inline double nowMs()
{
    return std::chrono::duration<double, std::milli> (std::chrono::steady_clock::now().time_since_epoch()).count();
}
struct SpinLock
{
    std::atomic_flag f = ATOMIC_FLAG_INIT;
    bool try_lock() noexcept { return ! f.test_and_set (std::memory_order_acquire); }
    void lock() noexcept { while (! try_lock()) {} }
    void unlock() noexcept { f.clear (std::memory_order_release); }
};
}
