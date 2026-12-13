#include "lab/SdPattern.h"

namespace sdtest {
namespace {

// xorshift32, restarted every 4 bytes from the absolute offset.
inline uint32_t word(uint32_t position, uint32_t seed) {
  uint32_t x = (position >> 2) * 2654435761u ^ seed;
  if (x == 0) x = 0x9E3779B9u;
  x ^= x << 13;
  x ^= x >> 17;
  x ^= x << 5;
  return x;
}

inline uint8_t byteAt(uint32_t position, uint32_t seed) {
  return static_cast<uint8_t>(word(position, seed) >> (8 * (position & 3)));
}

}  // namespace

void fill(uint8_t* buffer, size_t length, uint32_t offset, uint32_t seed) {
  for (size_t i = 0; i < length; ++i) buffer[i] = byteAt(offset + static_cast<uint32_t>(i), seed);
}

long verify(const uint8_t* buffer, size_t length, uint32_t offset, uint32_t seed) {
  for (size_t i = 0; i < length; ++i) {
    if (buffer[i] != byteAt(offset + static_cast<uint32_t>(i), seed)) return static_cast<long>(i);
  }
  return -1;
}

uint32_t kilobytesPerSecond(uint64_t bytes, uint64_t micros) {
  if (micros == 0) return 0;
  return static_cast<uint32_t>(bytes * 1000000ULL / 1024ULL / micros);
}

}  // namespace sdtest
