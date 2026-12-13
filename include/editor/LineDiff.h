#pragma once

#include <stddef.h>
#include <stdint.h>

#include "core/Psram.h"

// Line diff (Myers' O(ND) algorithm) used to review an AI-proposed version
// of a file before applying it.
namespace diff {

enum class Op : uint8_t { kEqual, kDelete, kInsert };

struct Run {
  Op op;
  uint32_t a;      // first line in the old text (kEqual, kDelete)
  uint32_t b;      // first line in the new text (kEqual, kInsert)
  uint32_t count;
};

struct Stats {
  uint32_t inserted{0};
  uint32_t deleted{0};
  uint32_t hunks{0};
};

// Fills `out` with runs that turn `a` into `b`.  When the texts differ in
// more than `maxEdits` lines, falls back to replacing the changed middle
// block (common prefix and suffix are still kept) and returns false.
bool lines(const PVector<PString>& a, const PVector<PString>& b, PVector<Run>& out,
           uint32_t maxEdits = 800);
Stats stats(const PVector<Run>& runs, uint32_t context = 2);

}  // namespace diff
