#pragma once

#include <atomic>
#include <cstddef>
#include <cstdint>
#include <cstring>

namespace voice {

// Byte queue between one writer task and one reader task (sound on its way to
// the speaker, or from the microphone).  The memory belongs to the caller and
// its size must be a power of two.  Only plain loads and stores are atomic
// here, but the object itself must stay in internal RAM (the memory may be in
// PSRAM).
class PcmRing {
 public:
  void attach(uint8_t* memory, size_t capacity) {
    memory_ = memory;
    capacity_ = capacity;
    reset();
  }
  // Both sides must be quiet.
  void reset() {
    head_ = 0;
    tail_ = 0;
    cut_ = 0;
  }
  uint8_t* memory() const { return memory_; }
  size_t capacity() const { return capacity_; }

  // Writer side.
  size_t room() const { return capacity_ - (head_.load() - tail_.load()); }
  size_t write(const void* data, size_t length) {
    const size_t head = head_.load();
    const size_t free = room();
    if (length > free) length = free;
    if (length == 0) return 0;
    const size_t at = head & (capacity_ - 1);
    const size_t first = length < capacity_ - at ? length : capacity_ - at;
    memcpy(memory_ + at, data, first);
    memcpy(memory_, static_cast<const uint8_t*>(data) + first, length - first);
    head_.store(head + length);
    return length;
  }
  // Everything written so far is to be skipped by the reader.
  void cut() { cut_.store(head_.load()); }
  size_t written() const { return head_.load(); }

  // Reader side.
  size_t available() const { return head_.load() - start(); }
  size_t read(void* out, size_t length) {
    size_t tail = start();
    const size_t ready = head_.load() - tail;
    if (length > ready) length = ready;
    if (length > 0) {
      const size_t at = tail & (capacity_ - 1);
      const size_t first = length < capacity_ - at ? length : capacity_ - at;
      memcpy(out, memory_ + at, first);
      memcpy(static_cast<uint8_t*>(out) + first, memory_, length - first);
      tail += length;
    }
    tail_.store(tail);
    return length;
  }
  void drop() { tail_.store(head_.load()); }
  size_t consumed() const { return start(); }

 private:
  // The reader's position, past anything the writer cut.
  size_t start() const {
    const size_t tail = tail_.load();
    const size_t cut = cut_.load();
    return static_cast<ptrdiff_t>(cut - tail) > 0 ? cut : tail;
  }
  uint8_t* memory_{nullptr};
  size_t capacity_{0};
  std::atomic<size_t> head_{0};
  std::atomic<size_t> tail_{0};
  std::atomic<size_t> cut_{0};
};

}  // namespace voice
