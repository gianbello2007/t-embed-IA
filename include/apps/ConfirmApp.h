#pragma once

#include "core/App.h"
#include "core/Psram.h"
#include "ui/RichText.h"

// "Posso fazer isto?": the AI wants to do something that cannot be undone.
// Closing the screen or leaving it alone means no.
//   rotate: choose · press: confirm · on the preview, rotate scrolls
class ConfirmApp : public App {
 public:
  enum class Answer : uint8_t { kPending, kYes, kNo };
  static constexpr uint32_t kTimeoutMs = 120000;

  // `preview` (a program, a text) may be empty; it is moved in.
  void ask(const char* title, const char* detail, PString&& preview, const char* previewName);
  Answer answer() const { return answer_; }
  bool timedOut() const { return answer_ == Answer::kPending && millis() - askedAt_ > kTimeoutMs; }
  // Nobody waits for the answer any more: closes as soon as it can.
  void withdraw();

  const char* name() const override { return "Confirmar"; }
  Icon icon() const override { return Icon::kAlert; }
  void onEnter() override;
  void onExit() override;
  bool handle(const InputEvent& event) override;
  void tick() override;
  void draw(Gfx& gfx) override;
  bool animating() const override { return fabsf(scroll_ - scrollTarget_) > 0.5f; }
  bool keepAwake() const override { return answer_ == Answer::kPending; }

 private:
  enum Button : uint8_t { kCancel, kSee, kDo };
  uint8_t buttons() const { return preview_.empty() ? 2 : 3; }
  Button button(uint8_t index) const { return index == 0 ? kCancel : index == 1 && !preview_.empty() ? kSee : kDo; }
  void close(Answer answer);

  PString title_;
  PString detail_;
  PString preview_;
  PString previewName_;
  RichText view_;
  Answer answer_{Answer::kNo};
  uint32_t askedAt_{0};
  uint8_t selected_{0};
  bool seeing_{false};
  bool withdrawn_{false};
  float scroll_{0};
  float scrollTarget_{0};
};
