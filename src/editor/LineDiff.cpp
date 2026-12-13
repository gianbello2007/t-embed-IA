#include "editor/LineDiff.h"

#include <string.h>

#include <algorithm>

namespace diff {
namespace {

uint32_t hashLine(const PString& text) {
  uint32_t h = 2166136261u;
  for (char c : text) {
    h ^= static_cast<uint8_t>(c);
    h *= 16777619u;
  }
  return h;
}

void push(PVector<Run>& out, Op op, uint32_t a, uint32_t b, uint32_t count) {
  if (count == 0) return;
  if (!out.empty()) {
    Run& last = out.back();
    if (last.op == op) {
      const bool contiguous = (op == Op::kEqual && last.a + last.count == a && last.b + last.count == b) ||
                              (op == Op::kDelete && last.a + last.count == a) ||
                              (op == Op::kInsert && last.b + last.count == b);
      if (contiguous) {
        last.count += count;
        return;
      }
    }
  }
  out.push_back(Run{op, a, b, count});
}

}  // namespace

bool lines(const PVector<PString>& a, const PVector<PString>& b, PVector<Run>& out,
           uint32_t maxEdits) {
  out.clear();
  const uint32_t n = static_cast<uint32_t>(a.size());
  const uint32_t m = static_cast<uint32_t>(b.size());
  uint32_t prefix = 0;
  while (prefix < n && prefix < m && a[prefix] == b[prefix]) ++prefix;
  uint32_t suffix = 0;
  while (suffix < n - prefix && suffix < m - prefix && a[n - 1 - suffix] == b[m - 1 - suffix]) {
    ++suffix;
  }
  const int32_t N = static_cast<int32_t>(n - prefix - suffix);
  const int32_t M = static_cast<int32_t>(m - prefix - suffix);

  push(out, Op::kEqual, 0, 0, prefix);
  auto tail = [&]() { push(out, Op::kEqual, n - suffix, m - suffix, suffix); };

  if (N == 0 || M == 0) {
    push(out, Op::kDelete, prefix, prefix, static_cast<uint32_t>(N));
    push(out, Op::kInsert, prefix, prefix, static_cast<uint32_t>(M));
    tail();
    return true;
  }

  PVector<uint32_t> ha(static_cast<size_t>(N));
  PVector<uint32_t> hb(static_cast<size_t>(M));
  for (int32_t i = 0; i < N; ++i) ha[i] = hashLine(a[prefix + i]);
  for (int32_t j = 0; j < M; ++j) hb[j] = hashLine(b[prefix + j]);
  auto equal = [&](int32_t x, int32_t y) {
    return ha[x] == hb[y] && a[prefix + x] == b[prefix + y];
  };

  const int32_t maxD = std::min<int32_t>(static_cast<int32_t>(maxEdits), N + M);
  PVector<int32_t> v(static_cast<size_t>(2 * maxD + 3), 0);
  const int32_t offset = maxD + 1;
  PVector<int32_t> trace;  // V for each d, k = -d..d step 2
  int32_t found = -1;
  for (int32_t d = 0; d <= maxD && found < 0; ++d) {
    for (int32_t k = -d; k <= d; k += 2) {
      int32_t x;
      if (k == -d || (k != d && v[offset + k - 1] < v[offset + k + 1])) {
        x = v[offset + k + 1];
      } else {
        x = v[offset + k - 1] + 1;
      }
      int32_t y = x - k;
      while (x < N && y < M && equal(x, y)) {
        ++x;
        ++y;
      }
      v[offset + k] = x;
      trace.push_back(x);
      if (x >= N && y >= M) {
        found = d;
        break;
      }
    }
  }

  if (found < 0) {
    push(out, Op::kDelete, prefix, prefix, static_cast<uint32_t>(N));
    push(out, Op::kInsert, prefix, prefix, static_cast<uint32_t>(M));
    tail();
    return false;
  }

  // Backtrack.  trace for d starts at d*(d+1)/2; k sits at (k + d) / 2.
  auto at = [&](int32_t d, int32_t k) {
    return trace[static_cast<size_t>(d) * (d + 1) / 2 + static_cast<size_t>((k + d) / 2)];
  };
  PVector<Run> reversed;
  int32_t x = N;
  int32_t y = M;
  for (int32_t d = found; d > 0; --d) {
    const int32_t k = x - y;
    const bool down = k == -d || (k != d && at(d - 1, k - 1) < at(d - 1, k + 1));
    const int32_t prevK = down ? k + 1 : k - 1;
    const int32_t prevX = at(d - 1, prevK);
    const int32_t prevY = prevX - prevK;
    const int32_t startX = down ? prevX : prevX + 1;
    const int32_t startY = down ? prevY + 1 : prevY;
    if (x > startX) {
      reversed.push_back(Run{Op::kEqual, static_cast<uint32_t>(startX), static_cast<uint32_t>(startY),
                             static_cast<uint32_t>(x - startX)});
    }
    if (down) {
      reversed.push_back(Run{Op::kInsert, static_cast<uint32_t>(prevX), static_cast<uint32_t>(prevY), 1});
    } else {
      reversed.push_back(Run{Op::kDelete, static_cast<uint32_t>(prevX), static_cast<uint32_t>(prevY), 1});
    }
    x = prevX;
    y = prevY;
  }
  if (x > 0) reversed.push_back(Run{Op::kEqual, 0, 0, static_cast<uint32_t>(x)});

  for (size_t i = reversed.size(); i-- > 0;) {
    const Run& run = reversed[i];
    push(out, run.op, run.a + prefix, run.b + prefix, run.count);
  }
  tail();
  return true;
}

Stats stats(const PVector<Run>& runs, uint32_t context) {
  Stats s;
  bool inHunk = false;
  for (const Run& run : runs) {
    if (run.op == Op::kEqual) {
      if (run.count > 2 * context) inHunk = false;
      continue;
    }
    if (!inHunk) ++s.hunks;
    inHunk = true;
    if (run.op == Op::kInsert) {
      s.inserted += run.count;
    } else {
      s.deleted += run.count;
    }
  }
  return s;
}

}  // namespace diff
