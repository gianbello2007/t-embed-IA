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

enum class ChatRole : uint8_t { kUser, kAssistant };

struct ChatMessage {
  ChatRole role{ChatRole::kUser};
  PString text;
  PVector<ChatAttachment> attachments;
  // Claude: the reply's content blocks as a JSON array, replayed verbatim on
  // the next requests (thinking blocks must come back unchanged).
  PString blocks;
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
