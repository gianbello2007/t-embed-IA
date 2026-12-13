#include "lab/IrCodec.h"

namespace ir {
namespace {

// NEC: 9 ms + 4.5 ms leader, 560 us marks, 560 / 1690 us spaces, 32 bits LSB
// first (address, ~address, command, ~command), final 560 us mark.  The
// repeat code is 9 ms + 2.25 ms + 560 us.
constexpr uint16_t kNecLeaderMark = 9000;
constexpr uint16_t kNecLeaderSpace = 4500;
constexpr uint16_t kNecRepeatSpace = 2250;
// Samsung32: 4.5 ms + 4.5 ms leader, otherwise like NEC (address sent twice).
constexpr uint16_t kSamsungLeaderMark = 4500;
constexpr uint16_t kSamsungLeaderSpace = 4500;
constexpr uint16_t kBitMark = 560;
constexpr uint16_t kZeroSpace = 560;
constexpr uint16_t kOneSpace = 1690;
// Sony SIRC: 2.4 ms leader mark, 600 us spaces, marks of 1200 (1) or 600 (0),
// 7 command bits then 5, 8 or 13 address bits, LSB first.
constexpr uint16_t kSonyLeaderMark = 2400;
constexpr uint16_t kSonySpace = 600;
constexpr uint16_t kSonyOne = 1200;
constexpr uint16_t kSonyZero = 600;

bool decodeBits32(const uint16_t* p, size_t count, size_t start, uint32_t& value) {
  // 32 x (mark, space) and a final mark.
  if (count < start + 64 + 1) return false;
  value = 0;
  for (uint8_t bit = 0; bit < 32; ++bit) {
    const uint16_t mark = p[start + bit * 2];
    const uint16_t space = p[start + bit * 2 + 1];
    if (!matches(mark, kBitMark)) return false;
    if (matches(space, kOneSpace)) {
      value |= 1UL << bit;
    } else if (!matches(space, kZeroSpace)) {
      return false;
    }
  }
  return matches(p[start + 64], kBitMark);
}

bool decodeNec(const uint16_t* p, size_t count, Frame& f) {
  if (count < 2 || !matches(p[0], kNecLeaderMark)) return false;
  if (count >= 3 && matches(p[1], kNecRepeatSpace) && matches(p[2], kBitMark) && count <= 4) {
    f.protocol = Protocol::kNec;
    f.repeat = true;
    return true;
  }
  if (!matches(p[1], kNecLeaderSpace)) return false;
  uint32_t v = 0;
  if (!decodeBits32(p, count, 2, v)) return false;
  const uint8_t a = v & 0xFF, na = (v >> 8) & 0xFF, c = (v >> 16) & 0xFF, nc = (v >> 24) & 0xFF;
  if ((c ^ nc) != 0xFF) return false;
  f.raw = v;
  f.bits = 32;
  f.command = c;
  if ((a ^ na) == 0xFF) {
    f.protocol = Protocol::kNec;
    f.address = a;
  } else {
    f.protocol = Protocol::kNecExtended;
    f.address = static_cast<uint16_t>(v & 0xFFFF);
  }
  return true;
}

bool decodeSamsung(const uint16_t* p, size_t count, Frame& f) {
  if (count < 2 || !matches(p[0], kSamsungLeaderMark) || !matches(p[1], kSamsungLeaderSpace)) return false;
  uint32_t v = 0;
  if (!decodeBits32(p, count, 2, v)) return false;
  const uint8_t a = v & 0xFF, a2 = (v >> 8) & 0xFF, c = (v >> 16) & 0xFF, nc = (v >> 24) & 0xFF;
  if (a != a2 || (c ^ nc) != 0xFF) return false;
  f.protocol = Protocol::kSamsung;
  f.raw = v;
  f.bits = 32;
  f.address = a;
  f.command = c;
  return true;
}

bool decodeSony(const uint16_t* p, size_t count, Frame& f) {
  if (count < 2 || !matches(p[0], kSonyLeaderMark)) return false;
  // After the leader: (space, mark) pairs; the frame ends at the last mark.
  uint32_t v = 0;
  uint8_t bits = 0;
  size_t i = 1;
  while (i + 1 < count && bits < 20) {
    if (!matches(p[i], kSonySpace)) return false;
    const uint16_t mark = p[i + 1];
    if (matches(mark, kSonyOne)) {
      v |= 1UL << bits;
    } else if (!matches(mark, kSonyZero)) {
      return false;
    }
    ++bits;
    i += 2;
  }
  if (i != count) return false;  // leftovers that are not whole bits
  if (bits != 12 && bits != 15 && bits != 20) return false;
  f.protocol = Protocol::kSony;
  f.raw = v;
  f.bits = bits;
  f.command = static_cast<uint16_t>(v & 0x7F);
  f.address = static_cast<uint16_t>(v >> 7);
  return true;
}

size_t put(uint16_t* out, size_t capacity, size_t n, uint16_t value) {
  if (n < capacity) out[n] = value;
  return n + 1;
}

}  // namespace

const char* protocolName(Protocol protocol) {
  switch (protocol) {
    case Protocol::kNec:
      return "NEC";
    case Protocol::kNecExtended:
      return "NEC estendido";
    case Protocol::kSamsung:
      return "Samsung";
    case Protocol::kSony:
      return "Sony SIRC";
    case Protocol::kUnknown:
      break;
  }
  return "desconhecido";
}

bool matches(uint32_t measured, uint32_t expected) {
  // Receivers stretch marks and shorten spaces by up to ~100-150 us; the
  // remote's own clock adds a few percent.
  const uint32_t tolerance = expected * 30 / 100 + 120;
  return measured + tolerance >= expected && measured <= expected + tolerance;
}

bool decode(const uint16_t* pulses, size_t count, Frame& frame) {
  frame = Frame();
  if (pulses == nullptr || count < 2) return false;
  if (decodeNec(pulses, count, frame)) return true;
  frame = Frame();
  if (decodeSamsung(pulses, count, frame)) return true;
  frame = Frame();
  if (decodeSony(pulses, count, frame)) return true;
  frame = Frame();
  return false;
}

size_t encode(const Frame& frame, uint16_t* out, size_t capacity) {
  if (out == nullptr || frame.repeat) return 0;
  size_t n = 0;
  switch (frame.protocol) {
    case Protocol::kNec:
    case Protocol::kNecExtended:
    case Protocol::kSamsung: {
      uint32_t v = frame.raw;
      if (frame.protocol == Protocol::kNec) {
        v = (frame.address & 0xFFu) | ((~frame.address & 0xFFu) << 8) | ((frame.command & 0xFFu) << 16) |
            ((~frame.command & 0xFFu) << 24);
      } else if (frame.protocol == Protocol::kNecExtended) {
        v = frame.address | ((frame.command & 0xFFu) << 16) | ((~frame.command & 0xFFu) << 24);
      } else {
        v = (frame.address & 0xFFu) | ((frame.address & 0xFFu) << 8) | ((frame.command & 0xFFu) << 16) |
            ((~frame.command & 0xFFu) << 24);
      }
      const bool samsung = frame.protocol == Protocol::kSamsung;
      n = put(out, capacity, n, samsung ? kSamsungLeaderMark : kNecLeaderMark);
      n = put(out, capacity, n, samsung ? kSamsungLeaderSpace : kNecLeaderSpace);
      for (uint8_t bit = 0; bit < 32; ++bit) {
        n = put(out, capacity, n, kBitMark);
        n = put(out, capacity, n, (v >> bit) & 1 ? kOneSpace : kZeroSpace);
      }
      n = put(out, capacity, n, kBitMark);
      break;
    }
    case Protocol::kSony: {
      if (frame.bits != 12 && frame.bits != 15 && frame.bits != 20) return 0;
      const uint32_t v = (frame.command & 0x7Fu) | (static_cast<uint32_t>(frame.address) << 7);
      n = put(out, capacity, n, kSonyLeaderMark);
      for (uint8_t bit = 0; bit < frame.bits; ++bit) {
        n = put(out, capacity, n, kSonySpace);
        n = put(out, capacity, n, (v >> bit) & 1 ? kSonyOne : kSonyZero);
      }
      break;
    }
    case Protocol::kUnknown:
      return 0;
  }
  return n <= capacity ? n : 0;
}

uint8_t transmissions(Protocol protocol) {
  return protocol == Protocol::kSony ? 3 : 1;
}

uint32_t framePeriodUs(Protocol protocol) {
  return protocol == Protocol::kSony ? 45000 : 108000;
}

uint32_t carrierHz(Protocol protocol) {
  return protocol == Protocol::kSony ? 40000 : 38000;
}

}  // namespace ir
