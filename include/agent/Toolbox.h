#pragma once

#include <Arduino.h>

#include "agent/JsonArgs.h"
#include "agent/ToolSpecs.h"
#include "ai/Conversation.h"
#include "apps/ConfirmApp.h"
#include "core/Psram.h"
#include "core/Services.h"

// Carries out what the AI asks for (agent/ToolSpecs.h), one call at a time,
// from the UI task and without blocking it: start() a call, tick() every
// loop, and when done() read result().  Every call ends, by itself or by a
// time limit, with a text that tells the AI what happened.
//
// What cannot be undone (running code, changing or deleting a file) waits
// for the person on ConfirmApp.  On the computer it is the T-Embed PC program
// that checks each request and says which ones need that.  There is no
// function that transmits by radio or infrared, reads keys and passwords or
// changes the network.
namespace agent {

class Toolbox {
 public:
  void begin(Services& services) { services_ = &services; }
  // Drops the current call, if any.
  void start(const PString& name, const PString& input);
  void tick();
  // Ends the current call: its result says that the person cancelled.
  void cancel();

  bool busy() const { return state_ == State::kAsking || state_ == State::kWorking; }
  bool done() const { return state_ == State::kDone; }
  bool asking() const { return state_ == State::kAsking; }
  const PString& result() const { return result_; }
  bool failed() const { return failed_; }
  const ChatAttachment& image() const { return image_; }  // goes with the result
  // What it turned out to be, when describe() could not know; or "".
  const PString& label() const { return label_; }
  // What the person has to do meanwhile ("Aproxime o cartão"), or "".
  const char* hint() const { return state_ == State::kWorking ? hint_ : ""; }
  // An app waits for turnEnded().
  bool opening() const { return opening_ != nullptr; }
  // The AI finished its answer: opens the app that it asked for.
  void turnEnded();

  // One line for the person about a call that may not have run yet.
  static PString describe(const PString& name, const PString& input);
  // The <contexto> block that goes with a message of the person: everything
  // in the first one of a conversation, the time in the others.
  PString context(bool first);

 private:
  enum class State : uint8_t { kIdle, kAsking, kWorking, kDone };
  enum class Work : uint8_t { kNone, kScript, kNfc, kRadio, kWifi, kSearch, kPcLink, kPc };

  void finish(const char* text);  // success
  void fail(const char* text);
  void finish(PString&& text);
  void ask(const char* detail, PString&& preview, const char* previewName, const char* title = nullptr);
  void run();        // the call in id_/args_, already allowed
  void letGo();      // stops what the call holds

  void status();
  void leds();
  void sound();
  void adjust();
  void openApp();
  void addReminder();
  void listReminders();
  void removeReminder();
  bool cardPath(const char* key, bool write, PString& out);
  void listFiles();
  void readFile();
  void writeFile(bool allowed);
  void deleteFile(bool allowed);
  void startScript();
  void tickScript();
  void startNfc();
  void tickNfc();
  void startRadio();
  void tickRadio();
  void tickWifi();
  void remember();
  void forget();
  void tickSearch();
  void startPc();
  void sendPc();
  void tickPcLink();
  void tickPc();
  void finishPc(const char* detail);
  void readImage(const PString& path, uint32_t size, const char* mime);
  bool loadNotes(PString& out);

  Services* services_{nullptr};
  ConfirmApp confirm_;
  State state_{State::kIdle};
  Work work_{Work::kNone};
  ToolId id_{ToolId::kStatus};
  PString input_;  // as it came, for the computer
  JsonArgs args_;
  PString result_;
  bool failed_{false};
  ChatAttachment image_;
  PString label_;
  const char* hint_{""};
  char hintText_[96]{};  // for the ones that change
  uint32_t startedAt_{0};
  uint32_t limitMs_{0};

  App* opening_{nullptr};
  // Script.
  PString output_;
  bool outputCut_{false};
  bool scriptDraining_{false};  // stopped, but its task has not ended yet
  bool scriptTimedOut_{false};
  // Radio.
  uint32_t samples_{0};
  float sum_{0};
  float highest_{0};
  float lowest_{0};
  uint32_t lastSample_{0};
  uint32_t scanBefore_{0};
  bool usbAsked_{false};    // the question on screen is about the USB mode
  bool pcAnswered_{false};  // the person allowed what the computer asked
  bool searchDraining_{false};  // cancelled, but the AI task has not ended yet
};

}  // namespace agent
