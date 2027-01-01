#pragma once

// Based on https://github.com/pschatzmann/esp32-psram (AllocatorPSRAM.h,
// commit 7674a5f, MIT License, Copyright (c) 2025 Phil Schatzmann): extended to
// compile on all platforms, w/o using the STL.

#include <assert.h>
#include <stddef.h>
#include <stdlib.h>
#if defined(__AVR__)
#include <new.h>
#else
#include <new>
#endif
#if defined(ESP32)
#include <esp_heap_caps.h>
#elif defined(ARDUINO_ARCH_RP2040)
// defines RP2350_PSRAM_CS and pmalloc() if the board has PSRAM
#include <Arduino.h>
#endif

namespace tinyhttp {

/**
 * @brief Platform specific access to the PSRAM:
 * - ESP32
 * - Raspberry Pi Pico (RP2350 boards with PSRAM) using the arduino-pico core
 *   from Earle Philhower
 * .
 * All other platforms and boards use the regular heap.
 */
struct MemoryPSRAM {
  /// Allocates PSRAM: if this fails we use malloc to allocate regular RAM
  static void* allocate(size_t size) {
#if defined(ESP32)
    void* result = heap_caps_malloc(size, MALLOC_CAP_SPIRAM);
    return result != nullptr ? result : malloc(size);
#elif defined(RP2350_PSRAM_CS)
    void* result = pmalloc(size);
    return result != nullptr ? result : malloc(size);
#else
    return ::operator new(size);
#endif
  }

  /// Releases the memory which was provided by allocate()
  static void release(void* data) {
#if defined(ESP32)
    heap_caps_free(data);
#elif defined(RP2350_PSRAM_CS)
    // free supports both types of memory
    free(data);
#else
    ::operator delete(data);
#endif
  }
};

/**
 * @brief Custom allocator that uses the PSRAM of the ESP32 or Raspberry Pi Pico
 * @tparam T Type of elements to allocate
 *
 * If the PSRAM allocation fails (or if there is no PSRAM), it falls back to
 * regular RAM: see MemoryPSRAM for the supported platforms.
 */
template <typename T>
class AllocatorPSRAM {
 public:
  using value_type = T;
  using pointer = T*;
  using const_pointer = const T*;
  using reference = T&;
  using const_reference = const T&;
  using size_type = size_t;
  using difference_type = ptrdiff_t;

  /// Default constructor
  AllocatorPSRAM() noexcept {}

  /// Copy constructor from another allocator type
  template <typename U>
  AllocatorPSRAM(const AllocatorPSRAM<U>&) noexcept {}

  /// Allocates the (uninitialized) memory for n elements
  pointer allocate(size_type n) {
    // in Arduino exceptions are disabled!
    assert(n <= static_cast<size_type>(-1) / sizeof(T));
    void* p = MemoryPSRAM::allocate(n * sizeof(T));
    assert(p != nullptr);
    return static_cast<pointer>(p);
  }

  /// Releases the memory: the elements must have been destroyed before
  void deallocate(pointer p, size_type) noexcept { MemoryPSRAM::release(p); }

  /**
   * @brief Provides the allocator for another type
   */
  template <typename U>
  struct rebind {
    using other = AllocatorPSRAM<U>;
  };
};

}  // namespace tinyhttp
