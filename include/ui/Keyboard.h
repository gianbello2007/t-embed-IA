#pragma once

#include <Arduino.h>

#include <functional>

#include "core/App.h"
#include "text/SmartEntry.h"
#include "ui/Sheet.h"

// Full-screen keyboard driven by the encoder, in two shapes.
//
// Smart (text, names, searches): after each letter the likeliest next ones
// come first and whole Portuguese words wait to the left, so most letters
// take a turn or two.  See text/SmartEntry.h.
//
//   rotate            left: words · right: letters
//   press             type the key, or take the word
//
// Grid (passwords, commands, code, symbols): choose the row, press, choose
// the key, press.
//
// In both:
//   long press        menu: send, symbols, capitals, new line, cursor...
//   user button       erase (right after a word taken: takes it back)
//   user long press   cancel
class Keyboard : public App {
 public:
  using Done = std::function<void(bool accepted, const String& text)>;
  using Kind = SmartEntry::Kind;

  struct Options {
    const char* prompt{""};
    String initial{};
    bool password{false};
    bool multiline{false};
    size_t maxBytes{512};
    const char* okLabel{"OK"};
    Kind kind{Kind::kPlain};
    bool digits{false};  // the grid starts on the digits
  };

  // Configure before pushing it with AppManager::push().
  void open(const Options& options, Done done);

  const char* name() const override { return "Teclado"; }
  const char* title() const override { return prompt_.c_str(); }
  Icon icon() const override { return Icon::kKeyboard; }
  void onEnter() override;
  bool handle(const InputEvent& event) override;
  void draw(Gfx& gfx) override;
  bool animating() const override;
  void onExit() override;
  bool takesText() const override { return !finished_; }
  void insertText(const char* text, bool done) override;

 private:
  enum class Fn : uint8_t { kNone, kShift, kSpace, kBackspace, kLeft, kRight, kNewline, kOk };
  struct Key {
    const char* label;   // what is drawn
    const char* insert;  // what is typed (nullptr = label)
    Fn fn;
  };
  struct Rect {
    int16_t x, y, w, h;
  };
  // What the grid's knob is moving.
  enum class Stage : uint8_t { kRow, kKey, kTabs };
  enum MenuItem : uint8_t { kMenuOk, kMenuSymbols, kMenuLetters, kMenuShift, kMenuNewline, kMenuCursor,
                            kMenuDeleteWord, kMenuShape, kMenuCancel };

  bool gridOnly() const { return options_.password || options_.kind == Kind::kCode; }
  void useGrid(bool grid);
  void openMenu();
  void choose(int item);
  void textChanged(bool fits);
  void erase();
  void finish(bool accepted);
  Rect highlightTarget() const;
  void moveHighlight(uint32_t now);

  // Smart shape.
  void rotateSmart(bool forward, uint32_t gap);
  Rect ringRect(uint8_t position) const;
  void layoutText();
  void drawSmart(Gfx& gfx);

  // Grid shape.
  uint8_t keyCount() const;
  uint8_t rowOf(uint8_t key) const;
  Key keyAt(uint8_t index) const;
  Rect keyRect(uint8_t index) const;
  void rotateGrid(bool forward, uint32_t gap);
  void clickGrid();
  void startGrid();
  void drawGrid(Gfx& gfx);

  Options options_{};
  String prompt_{};
  Done done_{};
  SmartEntry entry_;
  Sheet menu_;
  bool grid_{false};
  bool symbolsOnce_{false};  // the grid was opened from the smart keyboard for one symbol
  bool movingCursor_{false};
  bool finished_{false};

  uint8_t selected_{0};  // smart: position in the ring · grid: key
  int16_t wordX_[WordPredictor::kMaxWords]{};
  int16_t wordW_[WordPredictor::kMaxWords]{};
  size_t lineStart_[2]{};  // what the two lines of the field show
  size_t lineEnd_[2]{};
  uint8_t cursorLine_{0};

  uint8_t category_{0};
  uint8_t row_{0};
  Stage stage_{Stage::kRow};

  uint32_t lastRotate_{0};
  uint32_t lastTyped_{0};
  uint32_t lastDelete_{0};
  uint32_t lastStep_{0};
  float highlightX_{0}, highlightY_{0}, highlightW_{0}, highlightH_{0};
};
