#pragma once

#include <Arduino.h>

#include "core/Psram.h"

class SpiBus;
class Storage;

struct ChatAttachment {
  PString path;  // on the MicroSD
  PString name;
  PString mime;
  uint32_t size{0};
  bool isText() const { return mime.compare(0, 5, "text/") == 0; }
};

// A function of the board that the AI asked for in a reply (agent/Toolbox.h
// carries it out) and what came of it.
struct ToolCall {
  PString id;      // the provider's, answered with the result
  PString name;
  PString input;   // JSON object, as the model wrote it
  PString label;   // for the person: "Lembrete: tirar o bolo"
  PString result;  // sent back to the model
  ChatAttachment image;  // goes with the result; none when the path is empty
  bool done{false};
  bool failed{false};
};

enum class ChatRole : uint8_t { kUser, kAssistant };

struct ChatMessage {
  ChatRole role{ChatRole::kUser};
  PString text;
  PVector<ChatAttachment> attachments;
  // User: facts the board adds for the AI (time, memory); sent, never shown.
  // Kept as sent, because the history must not change between requests.
  PString context;
  // The reply as the API wrote it, a JSON array replayed verbatim on the next
  // requests: Claude's content blocks (thinking must come back unchanged) or
  // Gemini's parts (thought signatures, the same).
  PString blocks;
  PVector<ToolCall> calls;  // assistant: their results follow this message
  PString provider;  // assistant: "claude" / "gemini"
  PString model;     // assistant: model that answered
  PString notice;    // assistant: why the reply is incomplete (shown, never sent)
  uint32_t time{0};  // unix seconds, 0 when the clock was not set
  uint32_t inputTokens{0};
  uint32_t outputTokens{0};
  // Failed, cancelled or refused replies stay visible but are not sent back.
  bool excluded{false};
};

struct Conversation {
  PString id;
  PString title;
  uint32_t created{0};
  uint32_t updated{0};
  PVector<ChatMessage> messages;

  void clear() {
    id.clear();
    title.clear();
    created = updated = 0;
    messages.clear();
  }
};

struct ConversationSummary {
  PString id;
  PString title;
  uint32_t updated{0};
  uint16_t messages{0};  // as recorded in the metadata line
};

// Chat history on the MicroSD, one JSON Lines file per conversation in
// /T-EMBED-AI/CHATS: a metadata line, then one line per message.  Saves are
// atomic (temporary file, then rename).  Every SD access holds the SPI lock.
class ConversationStore {
 public:
  static constexpr const char* kDirectory = "/T-EMBED-AI/CHATS";
  // Pictures that came with the result of a call; deleted with their chat.
  static constexpr const char* kImages = "/T-EMBED-AI/CHATS/IMAGENS";

  void begin(Storage& storage, SpiBus& bus);
  bool available() const;
  bool list(PVector<ConversationSummary>& out, size_t maxCount = 60);
  bool load(const char* id, Conversation& out);
  bool save(Conversation& conversation);
  bool remove(const char* id);
  // New id from the clock ("20261213-0152-3fa1") or from uptime and RNG.
  static void newId(char* out, size_t size);

 private:
  Storage* storage_{nullptr};
  SpiBus* bus_{nullptr};
};
