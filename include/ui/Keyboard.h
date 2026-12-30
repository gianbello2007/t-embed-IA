#pragma once

#include <Arduino.h>

#include <functional>

#include "core/App.h"

// Full-screen virtual keyboard driven by the encoder.
//
//   rotate            move the key highlight (faster spins skip keys)
//   press             type the highlighted key
//   long press        next category (abc, àé, 123, </>, ∑, LaTeX)
//   user button       backspace
//   user long press   cancel
//
// The bottom row always holds the function keys: shift/caps, space,
// backspace, cursor left/right, new line (multi-line mode) and OK.
class Keyboard : public App {
 public:
  using Done = std::function<void(bool accepted, const String& text)>;

  struct Options {
    const char* prompt{""};
    String initial{};
    bool password{false};
    bool multiline{false};
    size_t maxBytes{512};
    const char* okLabel{"OK"};
  };

  // Configure before pushing it with AppManager::push().
  void open(const Options& options, Done done);

  const char* name() const override { return "Teclado"; }
  const char* title() const override { return options_.prompt; }
  Icon icon() const override { return Icon::kKeyboard; }
  bool handle(const InputEvent& event) override;
  void draw(Gfx& gfx) override;
  bool animating() const override;
  void onExit() override;

 private:
  enum class Fn : uint8_t { kNone, kShift, kSpace, kBackspace, kLeft, kRight, kNewline, kOk };
  struct Key {
    const char* label;   // what is drawn
    const char* insert;  // what is typed (nullptr = label)
    Fn fn;
  };

  uint8_t keyCount() const;
  Key keyAt(uint8_t index) const;
  void press(const Key& key);
  void insertText(const char* text);
  void backspace();
  void finish(bool accepted);
  void keyRect(uint8_t index, int16_t& x, int16_t& y, int16_t& w, int16_t& h) const;

  Options options_{};
  Done done_{};
  String text_{};
  size_t cursor_{0};  // byte offset
  uint8_t category_{0};
  uint8_t selected_{0};
  bool shift_{false};
  bool caps_{false};
  bool finished_{false};
  uint32_t lastRotate_{0};
  uint32_t lastTyped_{0};
  uint32_t lastDelete_{0};
  float highlightX_{0}, highlightY_{0}, highlightW_{0};
  uint32_t lastStep_{0};
};
