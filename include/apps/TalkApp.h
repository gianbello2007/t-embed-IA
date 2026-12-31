#pragma once

#include "ai/Conversation.h"
#include "core/App.h"
#include "core/Psram.h"
#include "ui/Mascot.h"

class AiConfig;
class AiService;
class ConversationStore;
class Microphone;
class Speaker;

// "Bate-papo": a spoken conversation with Gemini.  It listens, answers out
// loud and listens again, hands free; the transcript is saved with the chats.
//
// The board has no echo cancellation, so it never listens while it speaks: a
// press interrupts the answer instead.
//   press: start / done talking / interrupt · turn: volume (voice before the
//   conversation) · user button: end, then leave
class TalkApp : public App {
 public:
  void begin(AiConfig& config, AiService& ai, ConversationStore& store, Microphone& mic, Speaker& speaker);
  // Every loop, also with another app on screen: finishes closing the
  // connection after the person has left.
  void service();

  const char* name() const override { return "Bate-papo"; }
  const char* summary() const override { return "Fale e ouça a resposta em voz alta"; }
  Icon icon() const override { return Icon::kVoice; }
  void onEnter() override;
  void onExit() override;
  bool handle(const InputEvent& event) override;
  void tick() override;
  void draw(Gfx& gfx) override;
  bool animating() const override;
  bool keepAwake() const override { return stage_ == Stage::kTalking; }

 private:
  enum class Stage : uint8_t { kIntro, kTalking, kEnded };
  enum class Turn : uint8_t {
    kConnecting,
    kListening,
    kWaiting,   // the person pressed "done"; the answer is on its way
    kSpeaking,
  };

  void start();
  void finish(const char* title, const char* message, bool good);
  void hangUp();
  void listen();
  void speak();
  void interrupt();
  void commit();
  bool answerReady() const;
  void feedMicrophone();
  void changeVolume(int step);
  PString systemPrompt() const;

  void drawIntro(Gfx& gfx);
  void drawTalking(Gfx& gfx);
  void drawBars(Gfx& gfx, int16_t cx, int16_t middle, uint16_t color);
  void drawCaption(Gfx& gfx, const PString& text, size_t visible, int16_t y, uint16_t color);
  size_t spokenChars() const;

  AiConfig* config_{nullptr};
  AiService* ai_{nullptr};
  ConversationStore* store_{nullptr};
  Microphone* mic_{nullptr};
  Speaker* speaker_{nullptr};
  Mascot mascot_;

  Stage stage_{Stage::kIntro};
  Turn turn_{Turn::kConnecting};
  uint32_t turnAt_{0};
  uint32_t activeAt_{0};      // last sign of life of the person or of Gemini
  bool closing_{false};       // the network side is still hanging up
  bool restart_{false};       // start again as soon as it has
  uint32_t interruptions_{0};
  uint32_t turns_{0};

  Conversation conversation_;
  bool saved_{false};
  PString heard_;
  PString said_;
  size_t speechFrom_{0};      // where this answer starts in the sound queue
  size_t captionStart_{0};    // first character on screen

  char title_[32]{};
  PString message_;
  bool good_{true};
  uint32_t volumeAt_{0};      // when the volume last changed (0: never)
  bool prefsDirty_{false};

  // Sound levels, newest first from the mascot outwards.
  static constexpr uint8_t kBars = 15;
  float bars_[kBars]{};
  uint32_t barsAt_{0};
};
