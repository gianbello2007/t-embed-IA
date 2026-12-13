#pragma once

#include <Arduino.h>
#include <freertos/FreeRTOS.h>
#include <freertos/semphr.h>
#include <freertos/task.h>

#include <atomic>

#include "ai/AiProvider.h"
#include "ai/ClaudeProvider.h"
#include "ai/GeminiProvider.h"
#include "net/HttpsClient.h"

class AiConfig;
class SpiBus;
class WiFiService;

// Runs AI requests in a FreeRTOS task on core 0, so the UI keeps drawing
// while TLS handshakes and streams are in progress.  One job at a time.
//
// The UI starts a job, polls state() and takeText() every frame, and calls
// acknowledge() once it has stored the final reply().  While a chat job runs
// the conversation passed to startChat() must not be modified.
class AiService {
 public:
  enum class State : uint8_t { kIdle, kConnecting, kWaiting, kStreaming, kDone, kFailed, kCancelled };
  enum class Job : uint8_t { kNone, kChat, kTranscribe, kModels };

  void begin(AiConfig& config, WiFiService& wifi, SpiBus& bus);

  // Each returns false and sets reply().error when the job cannot start.
  // `system` replaces the chat system prompt (editor and terminal requests).
  bool startChat(const Conversation& conversation, const char* system = nullptr);
  bool startTranscription(const uint8_t* wav, size_t length);  // buffer must outlive the job
  bool startModelList(AiProviderId provider);
  void cancel();
  void acknowledge();

  State state() const { return state_.load(); }
  Job job() const { return job_; }
  bool busy() const;
  bool finished() const;
  // Appends text streamed since the last call.  Returns the bytes added.
  size_t takeText(PString& into);
  const AiReply& reply() const { return reply_; }
  const PVector<AiModelInfo>& models() const { return models_; }
  AiProviderId jobProvider() const { return settings_.provider; }
  const PString& jobModel() const { return settings_.model; }
  uint32_t startedAt() const { return startedAt_; }
  uint32_t firstTokenAt() const { return firstTokenAt_.load(); }
  static const char* stateLabel(State state);

 private:
  static void taskEntry(void* self);
  void run();
  void runChat();
  size_t fitHistory(AiProvider& provider);
  void runTranscription();
  void runModels();
  bool prepare(Job job, AiProviderId provider);
  AiProvider& provider(AiProviderId id);
  void finish(State state);
  void systemPrompt(PString& out) const;

  AiConfig* config_{nullptr};
  WiFiService* wifi_{nullptr};
  SpiBus* bus_{nullptr};
  TaskHandle_t task_{nullptr};
  SemaphoreHandle_t textLock_{nullptr};

  ClaudeProvider claude_;
  GeminiProvider gemini_;
  HttpsClient http_;

  std::atomic<State> state_{State::kIdle};
  std::atomic<bool> cancel_{false};
  Job job_{Job::kNone};
  AiRequestSettings settings_;
  AiReply reply_;
  PString incoming_;
  PVector<AiModelInfo> models_;
  const Conversation* conversation_{nullptr};
  const uint8_t* wav_{nullptr};
  size_t wavLength_{0};
  uint32_t startedAt_{0};
  std::atomic<uint32_t> firstTokenAt_{0};
};
