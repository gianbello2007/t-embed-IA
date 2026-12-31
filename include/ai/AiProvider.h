#pragma once

#include <Arduino.h>

#include <functional>

#include "ai/AiConfig.h"
#include "ai/Conversation.h"
#include "core/Psram.h"
#include "net/HttpsClient.h"

// What one request needs, copied from AiConfig when the job starts.
struct AiRequestSettings {
  AiProviderId provider{AiProviderId::kClaude};
  PString model;
  PString system;
  uint16_t maxTokens{8192};
  uint8_t effort{1};
  bool fallback{true};
  // Retry mode after a 400 about replayed blocks: text-only history and no
  // beta features (the documented strip-and-retry recovery).
  bool compat{false};
  // Index of the first conversation message to send.  Older messages are
  // left out (from the front only) when the request would be too large.
  size_t firstMessage{0};
  // The assistant may use the functions of the board (agent/ToolSpecs.h) and
  // search the web.
  bool tools{false};
  bool webSearch{false};
};

// Filled by the provider while a reply streams (AI task only; the UI reads
// it after the job reaches a final state).
struct AiReply {
  PString text;
  PString blocks;  // content to replay (ChatMessage::blocks)
  PVector<ToolCall> calls;  // functions asked for
  PString model;
  PString stopReason;
  PString error;   // human-readable failure, empty on success
  PString notice;  // non-fatal remark (truncated, fallback model…)
  uint32_t inputTokens{0};
  uint32_t outputTokens{0};
  bool refused{false};
  bool truncated{false};
  bool runCalls{false};  // the reply ended to wait for `calls`
  bool paused{false};    // send the history again to let it go on

  void clear() {
    text.clear();
    blocks.clear();
    calls.clear();
    model.clear();
    stopReason.clear();
    error.clear();
    notice.clear();
    inputTokens = outputTokens = 0;
    refused = truncated = runCalls = paused = false;
  }
};

struct AiModelInfo {
  PString id;
  PString label;
};

// One remote AI API.  Only documented endpoints, headers and fields are used
// (see docs/API_INTEGRATION.md for the sources).
class AiProvider {
 public:
  using DeltaFn = std::function<void(const char* text, size_t length)>;
  static constexpr size_t kMaxHeaders = 5;

  virtual ~AiProvider() = default;
  virtual AiProviderId id() const = 0;
  virtual const char* host() const = 0;

  // Streaming chat.
  virtual String chatPath(const AiRequestSettings& settings) const = 0;
  virtual size_t chatHeaders(HttpHeader* out, const char* key,
                             const AiRequestSettings& settings) const = 0;
  virtual void writeChat(BodySink& sink, const Conversation& conversation,
                         const AiRequestSettings& settings) const = 0;
  virtual void beginStream(const AiRequestSettings& settings) = 0;
  // One server-sent event (`event` may be empty for data-only streams).
  // Returns false when the stream reported a fatal error.
  virtual bool onEvent(const PString& event, const PString& data, AiReply& reply,
                       const DeltaFn& delta) = 0;
  virtual void endStream(AiReply& reply) = 0;
  // HTTP error status + body → reply.error.  Returns true when a compat
  // retry may fix it.
  virtual bool describeError(int status, const String& body, const AiRequestSettings& settings,
                             AiReply& reply) const = 0;

  // Model list of the account.
  virtual String modelsPath(const String& pageToken) const = 0;
  virtual size_t authHeaders(HttpHeader* out, const char* key) const = 0;
  // Parses one page; returns the next page token (empty when done).
  virtual String parseModels(Stream& body, PVector<AiModelInfo>& out) const = 0;
};

// Shared helper: writes the user turn content of `message` (attachments and
// text) in each provider's format.
const char* mimeForPath(const char* path);

// BodySink that appends to a PString (block JSON, small bodies).
class PStringSink : public BodySink {
 public:
  explicit PStringSink(PString& out) : out_(out) {}
  using BodySink::write;
  bool counting() const override { return false; }
  void write(const char* data, size_t length) override { out_.append(data, length); }

 private:
  PString& out_;
};

// What the model is told about `call`: its result, or why there is none.
const char* toolResult(const ToolCall& call);
// The picture that goes with it, or nullptr.  Left out of the retry after an
// error, since an old model may refuse pictures there.
const ChatAttachment* toolImage(const ToolCall& call, const AiRequestSettings& settings);
// What the functions did, in words, for a request without functions.
PString callsAsText(const ChatMessage& message);
// "g1.example.com" of a web address, without "www.".
PString hostOf(const char* url);
// Adds "Fontes: a.com, b.com" to the reply; each source once, up to five.
void appendSources(AiReply& reply, const PVector<PString>& hosts);

// True when `haystack` contains `needle` (ASCII, case-insensitive).
bool containsIgnoreCase(const char* haystack, const char* needle);
