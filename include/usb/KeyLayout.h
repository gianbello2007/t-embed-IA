#pragma once

#include <stddef.h>
#include <stdint.h>

#include "core/Psram.h"

// Text → USB HID keystrokes for a given host keyboard layout.
//
// A HID keyboard sends key positions, not characters: the computer turns them
// into characters with the layout configured in its operating system.  The
// same report types "ç" on ABNT2 and ";" on a US layout, so the layout chosen
// here must match the computer's.  Accented letters are typed with the
// layout's dead keys (´ then a → á); characters a layout cannot produce are
// skipped and counted, never replaced silently.  Pure logic, tested on the host.
namespace hid {

enum class Layout : uint8_t { kAbnt2 = 0, kUs = 1, kUsInternational = 2 };
constexpr uint8_t kLayoutCount = 3;

// Modifier bits of the boot keyboard report.
constexpr uint8_t kCtrl = 0x01;
constexpr uint8_t kShift = 0x02;
constexpr uint8_t kAlt = 0x04;
constexpr uint8_t kGui = 0x08;
constexpr uint8_t kAltGr = 0x40;  // right Alt

// Usage IDs used outside the character tables.
constexpr uint8_t kKeyEnter = 0x28;
constexpr uint8_t kKeyEscape = 0x29;
constexpr uint8_t kKeyBackspace = 0x2A;
constexpr uint8_t kKeyTab = 0x2B;
constexpr uint8_t kKeySpace = 0x2C;
constexpr uint8_t kKeyRight = 0x4F;
constexpr uint8_t kKeyLeft = 0x50;
constexpr uint8_t kKeyDown = 0x51;
constexpr uint8_t kKeyUp = 0x52;
constexpr uint8_t kKeyHome = 0x4A;
constexpr uint8_t kKeyEnd = 0x4D;
constexpr uint8_t kKeyDelete = 0x4C;

// One key press (with modifiers) followed by a release of every key.
struct Stroke {
  uint8_t modifiers;
  uint8_t key;
};

struct Options {
  bool tabsAsSpaces{false};  // '\t' → 4 spaces instead of the Tab key
  bool stripIndent{false};   // drop leading spaces/tabs (editors that auto-indent)
};

struct Conversion {
  size_t characters{0};   // characters read (UTF-8 code points, '\r' excluded)
  size_t typed{0};        // characters turned into strokes
  size_t unsupported{0};  // characters skipped
  size_t lines{1};
  PString sample;         // up to 8 distinct skipped characters, for the preview
};

const char* name(Layout layout);
const char* shortName(Layout layout);  // "ABNT2", "US", "US-Intl"

// Appends the strokes of `text` (UTF-8) to `out`.
Conversion convert(Layout layout, const char* text, size_t length, PVector<Stroke>& out,
                   const Options& options = Options());

// Strokes of one character, or 0 when the layout cannot type it.  At most 2.
size_t strokesFor(Layout layout, uint32_t codepoint, Stroke out[2]);

}  // namespace hid
