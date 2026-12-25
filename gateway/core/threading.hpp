#pragma once
#include <chrono>
#include <optional>
#include <thread>

#if defined(_WIN32)
#ifndef NOMINMAX
#define NOMINMAX
#endif
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <windows.h>
#elif defined(__linux__)
#include <pthread.h>
#include <sched.h>
#endif
#if defined(__x86_64__) || defined(_M_X64)
#include <immintrin.h>
#endif

namespace ceg {

// Pins the calling thread to one CPU. Returns false when the platform refuses.
inline bool pin_current_thread(std::optional<unsigned> cpu) noexcept {
  if (!cpu) return false;
#if defined(_WIN32)
  return SetThreadAffinityMask(GetCurrentThread(), DWORD_PTR{1} << *cpu) != 0;
#elif defined(__linux__)
  cpu_set_t set;
  CPU_ZERO(&set);
  CPU_SET(*cpu, &set);
  return pthread_setaffinity_np(pthread_self(), sizeof(set), &set) == 0;
#else
  return false;
#endif
}

// What a pipeline thread does when it finds no work: burn the core for latency, or sleep
// briefly so that a fractional cloud vCPU is not throttled.
class IdleStrategy {
 public:
  explicit IdleStrategy(bool spin) noexcept : spin_(spin) {}
  void idle() const noexcept {
    if (spin_) {
#if defined(__x86_64__) || defined(_M_X64)
      _mm_pause();
#endif
    } else {
      std::this_thread::sleep_for(std::chrono::microseconds(50));
    }
  }

 private:
  bool spin_;
};

}  // namespace ceg
