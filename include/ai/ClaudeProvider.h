#pragma once

#include "ai/AiProvider.h"

// Anthropic Messages API (https://api.anthropic.com/v1/messages) with
// server-sent events.  Thinking stays at the model default (adaptive on the
// current models, display omitted); its blocks are kept and replayed
// unchanged, as the API requires for multi-turn conversations.
class ClaudeProvider : public AiProvider {
 public:
  AiProviderId id() const override { return AiProviderId::kClaude; }
  const char* host() const override { return "api.anthropic.com"; }

  String chatPath(const AiRequestSettings&) const override { return "/v1/messages"; }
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

  static bool supportsEffort(const char* model);
  static bool supportsFallback(const char* model);

 private:
  enum class Kind : uint8_t { kText, kThinking, kCall, kServerCall, kRaw };
  struct Block {
    Kind kind{Kind::kText};
    bool fallback{false};
    PString text;       // text, or the (possibly empty) thinking summary
    PString signature;  // thinking
    PString raw;        // redacted_thinking, fallback and unknown blocks, verbatim;
                        // of a call, everything but its input
    PString input;      // of a call: JSON, arriving in pieces
    PString citations;  // of a text: JSON objects separated by commas
    PString id;         // of a kCall
    PString name;
  };
  PVector<Block> blocks_;
  PString requested_;
  PVector<PString> sources_;  // sites cited
};
