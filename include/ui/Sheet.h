#pragma once

#include <Arduino.h>

#include "core/Event.h"
#include "ui/Gfx.h"
#include "ui/ListView.h"

// Bottom sheet menu shared by the apps: slides up over the screen, holds up
// to 20 actions, optional heading.  Drawn on top of the owner's content.
//
//   rotate move · press choose · user button close
class Sheet {
 public:
  static constexpr uint8_t kMaxItems = 20;
  static constexpr int kClosed = -1;    // handle(): sheet was dismissed
  static constexpr int kConsumed = -2;  // handle(): event used, nothing chosen
  static constexpr int kIgnored = -3;   // handle(): sheet not open

  struct Item {
    int id{0};
    Icon icon{Icon::kInfo};
    char title[40]{};
    char detail[28]{};
    uint16_t color{0};  // 0 = theme text
  };

  void open(const char* heading = nullptr);
  // Call after open(); returns false when full.
  bool add(int id, Icon icon, const char* title, const char* detail = nullptr, uint16_t color = 0);
  void close() { open_ = false; }
  bool isOpen() const { return open_; }
  uint8_t count() const { return count_; }

  // Returns the chosen item's id, or kClosed / kConsumed / kIgnored.
  int handle(const InputEvent& event);
  void draw(Gfx& gfx);
  bool animating() const;

 private:
  Item items_[kMaxItems];
  uint8_t count_{0};
  char heading_[48]{};
  bool open_{false};
  uint32_t openedAt_{0};
  ListView list_;
};

// Centered card with a title, a few lines of text and a progress bar, for
// long operations and confirmations drawn over an app.
namespace overlay {
void card(Gfx& gfx, const char* title, const char* line1, const char* line2 = nullptr,
          float progress = -1.0f, uint16_t accent = theme::kAccent);
// Darkens what is already drawn below the status bar.
void scrim(Gfx& gfx, float strength = 1.0f);
}  // namespace overlay
