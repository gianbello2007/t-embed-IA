#pragma once

#include <Arduino.h>

#include <functional>

#include "core/Event.h"
#include "ui/Gfx.h"

struct ListRow {
  const char* title{""};
  const char* detail{nullptr};  // right-aligned value, or nullptr
  Icon icon{Icon::kInfo};
  bool hasIcon{false};
  uint16_t titleColor{0};       // 0 = theme text
  uint16_t detailColor{0};      // 0 = muted
  bool chevron{false};
};

// Vertical menu with an animated highlight and smooth scrolling.
class ListView {
 public:
  using RowFn = std::function<ListRow(uint16_t index, char* scratch, size_t scratchSize)>;
  static constexpr int16_t kRowHeight = 28;

  void reset(uint16_t count, uint16_t selected = 0);
  void setCount(uint16_t count);
  uint16_t count() const;
  uint16_t selected() const;
  void select(uint16_t index, bool animate = true);
  // Rotation moves the selection; returns true when consumed.
  bool handle(const InputEvent& event);
  void draw(Gfx& gfx, int16_t top, int16_t height, const RowFn& row);
  bool animating() const;

 private:
  void step(int16_t viewRows);

  uint16_t count_{0};
  uint16_t selected_{0};
  float highlight_{0};  // animated row index
  float scroll_{0};     // animated first visible row (fractional)
  uint32_t lastStep_{0};
};
