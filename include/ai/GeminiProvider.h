#pragma once

#include "ai/AiProvider.h"

// Google Gemini API (generativelanguage.googleapis.com, v1beta) with
// streamGenerateContent?alt=sse.  Also used for voice transcription, since
// it accepts audio inline.
class GeminiProvider : public AiProvider {
 public:
  // Tried in order: each has its own daily quota, small on the free plan.
  static const char* const kSpeechModels[];
  static const uint8_t kSpeechModelCount;
  static const char* const kLiveModels[];
  static const uint8_t kLiveModelCount;
  static constexpr const char* kTranscriptionModel = "gemini-3.5-flash-lite";

  AiProviderId id() const override { return AiProviderId::kGemini; }
  const char* host() const override { return "generativelanguage.googleapis.com"; }

  String chatPath(const AiRequestSettings& settings) const override;
  size_t chatHeaders(HttpHeader* out, const char* key,
                     const AiRequestSettings& settings) const override;
  void writeChat(BodySink& sink, const Conversation& conversation,
                 const AiRequestSettings& settings) const override;
  void beginStream(const AiRequestSettings& settings) override;
  bool onEvent(const PString& event, const PString& data, AiReply& reply,
               const DeltaFn& delta) override;
  void endStream(AiReply& reply) override;
  bool describeError(int status, const String& body, const AiRequestSettings& settings,
                     AiReply& reply) const override;

  String modelsPath(const String& pageToken) const override;
  size_t authHeaders(HttpHeader* out, const char* key) const override;
  String parseModels(Stream& body, PVector<AiModelInfo>& out) const override;

  // Voice: non-streaming generateContent with a WAV recording inline.
  String transcriptionPath(const char* model) const;
  void writeTranscription(BodySink& sink, const uint8_t* wav, size_t length) const;
  // Reads the response body; fills `text` or `error`.
  void parseTranscription(Stream& body, PString& text, PString& error) const;

  // Speech: the text read aloud, streamed as base64 PCM (24 kHz, 16-bit).
  String speechPath(const char* model) const;
  void writeSpeech(BodySink& sink, const PString& text, const char* voice) const;
  // WebSocket of the Live API (voice/LiveSession.h).
  String livePath() const;

 private:
  // Adds `text` to parts_, joined to the previous part when that is plain text.
  void addText(const char* text, size_t length);
  void closeText();

  PString parts_;     // of the reply, to replay: JSON objects separated by commas
  PString openText_;  // plain text not in parts_ yet
  bool signed_{false};
  PVector<PString> sources_;
  PString finishReason_;
  PString blockReason_;
};
