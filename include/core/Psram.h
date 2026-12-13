#pragma once

#include <Arduino.h>
#include <esp_heap_caps.h>

#include <string>
#include <vector>

// Containers that live in PSRAM, so chat history, layouts and request
// buffers never compete with Wi-Fi and TLS for internal RAM.  Falls back to
// the normal heap when the board has no PSRAM.
inline void* psramAlloc(size_t size) {
  void* p = heap_caps_malloc(size, MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
  return p != nullptr ? p : malloc(size);
}

template <typename T>
struct PsramAllocator {
  using value_type = T;
  PsramAllocator() = default;
  template <typename U>
  PsramAllocator(const PsramAllocator<U>&) {}
  T* allocate(size_t n) {
    void* p = psramAlloc(n * sizeof(T));
    if (p == nullptr) abort();
    return static_cast<T*>(p);
  }
  void deallocate(T* p, size_t) { heap_caps_free(p); }
  template <typename U>
  bool operator==(const PsramAllocator<U>&) const { return true; }
  template <typename U>
  bool operator!=(const PsramAllocator<U>&) const { return false; }
};

using PString = std::basic_string<char, std::char_traits<char>, PsramAllocator<char>>;
template <typename T>
using PVector = std::vector<T, PsramAllocator<T>>;
