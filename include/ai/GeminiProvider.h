#pragma once

#include "ai/AiProvider.h"

// Google Gemini API (generativelanguage.googleapis.com, v1beta) with
// streamGenerateContent?alt=sse.  Also used for voice transcription, since
// it accepts audio inline.
class GeminiProvider : public AiProvider {
 public:
  static constexpr const char* kTranscriptionModel = "gemini-3.5-flash-lite";

  AiProviderId id() const override { return AiProviderId::kGemini; }
  const char* host() const override { return "generativelanguage.googleapis.com"; }

  String chatPath(const AiRequestSettings& settings) const override;
  size_t chatHeaders(HttpHeader* out, const char* key,
                     const AiRequestSettings& settings) const override;
  void writeChat(BodySink& sink, const Conversation& conversation,
                 const AiRequestSettings& settings) const override;
  void beginStream(const AiRequestSettings& settings) override;
  bool onEvent(const String& event, const String& data, AiReply& reply,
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

 private:
  PString finishReason_;
  PString blockReason_;
};
