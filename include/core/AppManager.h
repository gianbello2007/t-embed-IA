#pragma once

#include <Arduino.h>

#include "core/App.h"

// Screen stack, frame scheduler, status bar, toasts and transitions.
class AppManager {
 public:
  static constexpr uint8_t kMaxDepth = 8;

  void begin(Services& services, App* root);
  void push(App* app);   // slides in from the right
  void pop();            // slides back
  void replace(App* app);  // closes the top screen and opens `app` in its place
  void home();           // back to the launcher
  App* top() const;
  uint8_t depth() const;
  bool contains(const App* app) const;

  void handle(const InputEvent& event);
  void tick();
  void requestFrame();

  // Short message over the bottom of the screen.
  void toast(const char* text, uint16_t color = 0xFFFF, uint16_t durationMs = 1800);
  uint32_t lastInputAt() const;

 private:
  // `barBefore`: the screen being left shows the status bar.
  void startTransition(bool forward, bool barBefore);
  void endTransition();
  bool aiInBackground(App& app) const;
  void render();
  void drawStatusBar(Gfx& gfx, App& app);
  void drawToast(Gfx& gfx);

  Services* services_{nullptr};
  App* stack_[kMaxDepth]{};
  App* closing_{nullptr};
  uint8_t depth_{0};

  bool transitioning_{false};
  bool transitionForward_{true};
  bool transitionDrawn_{false};
  int16_t transitionTop_{0};
  uint32_t transitionStart_{0};

  bool frameRequested_{true};
  uint32_t lastFrame_{0};
  uint32_t lastInput_{0};

  char toast_[64]{};
  uint16_t toastColor_{0xFFFF};
  uint32_t toastStart_{0};
  uint16_t toastDuration_{0};
};
