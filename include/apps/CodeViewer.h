#pragma once

#include <functional>

#include "ai/CodeBlocks.h"
#include "apps/CodeActions.h"
#include "core/App.h"
#include "core/Psram.h"
#include "editor/Syntax.h"
#include "ui/Sheet.h"

// Read-only, syntax-highlighted view of one code block from an AI reply,
// with its actions (run it when it is Python or JavaScript, open in the
// editor, save, copy, type on the computer through the USB keyboard, ask for
// a change).
//
//   rotate scroll · press actions · button back
class CodeViewer : public App {
 public:
  using AskChange = std::function<void(size_t number)>;

  // Configure before pushing.  `ask` is offered as "Pedir alteração" when set.
  void open(const CodeBlock& block, size_t number, CodeActions& actions, AskChange ask = nullptr);

  const char* name() const override { return "Código"; }
  const char* title() const override;
  Icon icon() const override { return Icon::kCode; }
  void onEnter() override;
  void onExit() override;
  bool handle(const InputEvent& event) override;
  void draw(Gfx& gfx) override;
  bool animating() const override { return sheet_.animating(); }

 private:
  enum Action : int { kEdit = 1, kSave, kCopy, kType, kAsk, kRun };
  struct Row {
    uint32_t line;
    uint32_t start;  // byte range in lines_[line]
    uint32_t end;
  };

  void layout(Gfx& gfx);
  void openActions();
  int16_t visibleRows(Gfx& gfx) const;

  CodeBlock block_;
  size_t number_{0};
  CodeActions* actions_{nullptr};
  AskChange ask_{};
  syntax::Lang lang_{syntax::Lang::kPlain};
  PVector<PString> lines_;  // tabs expanded
  PVector<Row> rows_;
  PVector<syntax::Span> spans_;
  size_t top_{0};
  bool laidOut_{false};
  uint32_t lastRotate_{0};
  Sheet sheet_;
  mutable char title_[56]{};
};
