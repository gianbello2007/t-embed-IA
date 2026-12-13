#pragma once

#include <esp_heap_caps.h>

#include <new>

// Owns one object of type T placed in PSRAM (internal RAM if the board has
// none).  The apps live in these boxes: only the UI task touches them, never
// an interrupt, so the slower external RAM is safe for them, and the 25 KB
// or so they take stays free in internal RAM for Wi-Fi, TLS and FreeRTOS.
//
// create() is called from setup(), after Arduino has initialised the PSRAM;
// a global constructor would run too early for that.
template <typename T>
class PsramBox {
 public:
  PsramBox() = default;
  PsramBox(const PsramBox&) = delete;
  PsramBox& operator=(const PsramBox&) = delete;
  ~PsramBox() {
    if (object_ != nullptr) {
      object_->~T();
      heap_caps_free(object_);
    }
  }

  bool create() {
    if (object_ != nullptr) return true;
    const size_t alignment = alignof(T) < 4 ? 4 : alignof(T);
    void* memory = heap_caps_aligned_alloc(alignment, sizeof(T), MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
    inPsram_ = memory != nullptr;
    if (memory == nullptr) memory = heap_caps_aligned_alloc(alignment, sizeof(T), MALLOC_CAP_8BIT);
    if (memory == nullptr) return false;
    object_ = new (memory) T();
    return true;
  }

  T* get() const { return object_; }
  T* operator->() const { return object_; }
  T& operator*() const { return *object_; }
  bool inPsram() const { return inPsram_; }

 private:
  T* object_{nullptr};
  bool inPsram_{false};
};
