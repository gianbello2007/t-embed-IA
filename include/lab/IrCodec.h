#pragma once

#include <cstddef>
#include <cstdint>

// Infrared remote frames: decoding captured pulse trains and encoding frames
// to send again.  Pure logic (no hardware), tested on the host.
//
// A pulse train is a list of durations in microseconds that alternate
// mark (carrier on, receiver output low) and space, starting with a mark.
//
// Only three common consumer protocols are understood: NEC (and its 16-bit
// address variant), Samsung32 and Sony SIRC.  The Hardware Lab sends a frame
// only after it was decoded from the user's own remote, never a code list.
namespace ir {

enum class Protocol : uint8_t { kUnknown, kNec, kNecExtended, kSamsung, kSony };

struct Frame {
  Protocol protocol{Protocol::kUnknown};
  uint16_t address{0};
  uint16_t command{0};
  uint8_t bits{0};       // data bits in the frame (32 for NEC/Samsung, 12/15/20 for Sony)
  uint32_t raw{0};       // data bits as received, LSB first
  bool repeat{false};    // NEC repeat code (button held down)
};

constexpr size_t kMaxPulses = 160;

const char* protocolName(Protocol protocol);

// True when `measured` is within the protocol tolerance of `expected`.
bool matches(uint32_t measured, uint32_t expected);

// Decodes one frame.  Returns false (frame.protocol = kUnknown) when the
// train is not one of the supported protocols.
bool decode(const uint16_t* pulses, size_t count, Frame& frame);

// Fills `out` with the pulse train of `frame` (one transmission, without
// the trailing gap).  Returns the number of durations, 0 when the frame
// cannot be encoded (unknown protocol, repeat code, too many pulses).
size_t encode(const Frame& frame, uint16_t* out, size_t capacity);

// Sony remotes send each frame three times, 45 ms apart (start to start).
uint8_t transmissions(Protocol protocol);
uint32_t framePeriodUs(Protocol protocol);

// Carrier frequency used to send `protocol`, in Hz.
uint32_t carrierHz(Protocol protocol);

}  // namespace ir
