#pragma once

#include <Arduino.h>

#include "core/Event.h"
#include "core/Services.h"
#include "ui/Gfx.h"

// Base class of every screen.
//
// Lifecycle: onEnter() when it becomes visible (allocate here), onExit()
// when it leaves the stack (free here).  handle() gets input first and
// returns true when it consumed the event; unconsumed "back" closes the app.
// draw() paints the content area (below the status bar) into the frame.
class App {
 public:
  virtual ~App() = default;

  virtual const char* name() const = 0;
  virtual Icon icon() const { return Icon::kInfo; }
  virtual const char* title() const { return name(); }
  // One line about the app, under the launcher.
  virtual const char* summary() const { return ""; }
  virtual bool showStatusBar() const { return true; }

  virtual void onEnter() {}
  virtual void onExit() {}
  virtual void onResume() {}  // a screen above it was closed
  virtual bool handle(const InputEvent& event) = 0;
  virtual void tick() {}
  virtual void draw(Gfx& gfx) = 0;
  // True while the app needs continuous frames (animations, streaming).
  virtual bool animating() const { return false; }
  // True while the screen must not dim (so the first press acts instead of
  // only waking the screen): typing on the computer, sending a file.
  virtual bool keepAwake() const { return false; }
  // True while the screen sets the backlight itself (Hardware Lab brightness
  // test): no dimming, and input does not restore the configured level.
  virtual bool ownsBacklight() const { return false; }
  // Text written on the phone (Celular app): a screen with an open text field
  // says so and takes it at the cursor; `done` presses its OK.
  virtual bool takesText() const { return false; }
  virtual void insertText(const char*, bool /*done*/) {}

  void attach(Services* services) { services_ = services; }
  void invalidate() { dirty_ = true; }
  bool consumeDirty() {
    const bool dirty = dirty_;
    dirty_ = false;
    return dirty;
  }

 protected:
  Services* services_{nullptr};

 private:
  bool dirty_{true};
};
