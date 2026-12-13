#pragma once

#include <functional>

#include "core/App.h"
#include "core/Psram.h"

class AiService;
class Microphone;

// Records speech with the PDM microphone and transcribes it with Gemini.
//   press: stop and transcribe · user button: cancel
class VoiceApp : public App {
 public:
  using Done = std::function<void(const PString& text)>;

  void begin(AiService& ai, Microphone& mic);
  void open(Done done);

  const char* name() const override { return "Voz"; }
  const char* title() const override { return "Ditado"; }
  Icon icon() const override { return Icon::kMic; }
  void onEnter() override;
  void onExit() override;
  bool handle(const InputEvent& event) override;
  void tick() override;
  void draw(Gfx& gfx) override;
  bool animating() const override { return true; }

 private:
  enum class Stage : uint8_t { kRecording, kTranscribing, kFailed };
  void transcribe();
  void fail(const char* message);

  AiService* ai_{nullptr};
  Microphone* mic_{nullptr};
  Done done_{};
  Stage stage_{Stage::kRecording};
  PString message_;
};
