#pragma once

#include <cstddef>
#include <cstdint>

// Pseudo-random test pattern for the MicroSD read/write test: every block
// depends on its offset, so a misplaced or stale block is caught.  Pure
// logic, tested on the host.
namespace sdtest {

void fill(uint8_t* buffer, size_t length, uint32_t offset, uint32_t seed);
// Index of the first byte that differs, or -1 when the block is intact.
long verify(const uint8_t* buffer, size_t length, uint32_t offset, uint32_t seed);
// KB/s for `bytes` moved in `micros` (0 when nothing was measured).
uint32_t kilobytesPerSecond(uint64_t bytes, uint64_t micros);

}  // namespace sdtest
