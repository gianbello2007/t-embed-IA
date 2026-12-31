#include "phone/ScreenCodec.h"

namespace screencodec {
namespace {

constexpr int32_t kLongest = 0xFFFF;

inline uint8_t slot(uint16_t color) { return static_cast<uint8_t>(static_cast<uint16_t>(color * 0x9E37u) >> 10); }

inline uint8_t* put(uint8_t* out, uint8_t op, uint8_t longOp, int32_t shortest, int32_t count) {
  if (count <= shortest) {
    *out++ = static_cast<uint8_t>(op | (count - 1));
    return out;
  }
  *out++ = longOp;
  *out++ = static_cast<uint8_t>(count);
  *out++ = static_cast<uint8_t>(count >> 8);
  return out;
}

}  // namespace

size_t encode(const uint16_t* before, const uint16_t* now, int width, int height, uint8_t* out) {
  const int32_t total = static_cast<int32_t>(width) * height;
  uint16_t table[64] = {};
  const uint8_t* const start = out;
  uint16_t last = 0;
  int32_t i = 0;
  while (i < total) {
    const int32_t most = total - i < kLongest ? total - i : kLongest;
    int32_t same = 0;
    if (before != nullptr) {
      while (same < most && now[i + same] == before[i + same]) ++same;
    } else {
      while (same < most && now[i + same] == 0) ++same;
    }
    if (i + same == total) break;  // the rest did not change
    int32_t run = 0;
    int32_t up = 0;
    if (same < 64) {  // a long stretch without changes is never worth beating
      while (run < most && now[i + run] == last) ++run;
      if (i >= width) {
        while (up < most && now[i + up] == now[i + up - width]) ++up;
      }
    }
    int32_t used;
    if (same > 0 && same >= run && same >= up) {
      out = put(out, kSkip, kLongSkip, 64, used = same);
    } else if (run > 0 && run >= up) {
      out = put(out, kRun, kLongRun, 64, used = run);
    } else if (up > 0) {
      out = put(out, kUp, kLongUp, 32, used = up);
    } else {
      const uint16_t color = now[i];
      const uint8_t at = slot(color);
      if (table[at] == color) {
        *out++ = static_cast<uint8_t>(kTable | at);
      } else {
        table[at] = color;
        const uint8_t* bytes = reinterpret_cast<const uint8_t*>(&now[i]);
        *out++ = kColor;
        *out++ = bytes[0];
        *out++ = bytes[1];
      }
      used = 1;
    }
    i += used;
    last = now[i - 1];
  }
  return static_cast<size_t>(out - start);
}

bool decode(const uint8_t* data, size_t length, uint16_t* screen, int width, int height) {
  const int32_t total = static_cast<int32_t>(width) * height;
  uint16_t table[64] = {};
  uint16_t last = 0;
  int32_t i = 0;
  size_t at = 0;
  while (at < length) {
    const uint8_t op = data[at++];
    int32_t count = 1;
    uint8_t kind = op;
    if (op < kTable) {
      count = (op & 0x3F) + 1;
      kind = op & 0x40;
    } else if (op < kUp) {
      kind = kTable;
    } else if (op < kLongSkip) {
      count = (op & 0x1F) + 1;
      kind = kUp;
    } else if (op <= kColor) {
      if (length - at < 2) return false;
      if (op != kColor) count = data[at] | data[at + 1] << 8;
      at += 2;
      kind = op == kLongSkip ? kSkip : op == kLongRun ? kRun : op == kLongUp ? kUp : kColor;
    } else {
      return false;
    }
    if (count < 1 || count > total - i) return false;
    switch (kind) {
      case kSkip:
        break;
      case kRun:
        for (int32_t n = 0; n < count; ++n) screen[i + n] = last;
        break;
      case kUp:
        if (i < width) return false;
        for (int32_t n = 0; n < count; ++n) screen[i + n] = screen[i + n - width];
        break;
      case kTable:
        screen[i] = table[op & 0x3F];
        break;
      default: {
        uint8_t* bytes = reinterpret_cast<uint8_t*>(&screen[i]);
        bytes[0] = data[at - 2];
        bytes[1] = data[at - 1];
        table[slot(screen[i])] = screen[i];
      }
    }
    i += count;
    last = screen[i - 1];
  }
  return true;
}

}  // namespace screencodec
