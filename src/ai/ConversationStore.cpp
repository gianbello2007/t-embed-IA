#include "ai/Conversation.h"

#include <SD.h>
#include <esp_random.h>
#include <esp_task_wdt.h>
#include <time.h>

#include <algorithm>

#include "core/JsonAlloc.h"
#include "hardware/SpiBus.h"
#include "hardware/Storage.h"
#include "net/HttpsClient.h"

namespace {
class Lock {
 public:
  explicit Lock(SpiBus* bus) : bus_(bus) {
    if (bus_ != nullptr) bus_->lock();
  }
  ~Lock() {
    if (bus_ != nullptr) bus_->unlock();
  }

 private:
  SpiBus* bus_;
};

// Writes JSON through BodySink's escaping into an open file (caller holds
// the SPI lock for the whole save).
class FileSink : public BodySink {
 public:
  explicit FileSink(File& file) : file_(file) {}
  using BodySink::write;
  bool counting() const override { return false; }
  void write(const char* data, size_t length) override {
    if (failed_ || length == 0) return;
    if (file_.write(reinterpret_cast<const uint8_t*>(data), length) != length) fail("write");
  }

 private:
  File& file_;
};

void writeNumber(BodySink& out, const char* key, uint32_t value) {
  char buffer[32];
  snprintf(buffer, sizeof(buffer), ",\"%s\":%lu", key, static_cast<unsigned long>(value));
  out.write(buffer);
}

void writeField(BodySink& out, const char* key, const PString& value) {
  out.write(",\"");
  out.write(key);
  out.write("\":");
  out.jsonString(value.data(), value.size());
}

PString path(const char* id, const char* extension) {
  PString out(ConversationStore::kDirectory);
  out += '/';
  out += id;
  out += extension;
  return out;
}

void assign(PString& target, const char* value) {
  target.assign(value != nullptr ? value : "");
}
}  // namespace

void ConversationStore::begin(Storage& storage, SpiBus& bus) {
  storage_ = &storage;
  bus_ = &bus;
}

bool ConversationStore::available() const {
  return storage_ != nullptr && storage_->isMounted();
}

void ConversationStore::newId(char* out, size_t size) {
  const time_t now = time(nullptr);
  const uint16_t salt = static_cast<uint16_t>(esp_random());
  if (now > 1700000000) {
    struct tm local;
    localtime_r(&now, &local);
    char stamp[20];
    strftime(stamp, sizeof(stamp), "%Y%m%d-%H%M%S", &local);
    snprintf(out, size, "%s-%04x", stamp, salt);
  } else {
    snprintf(out, size, "x%08lx-%04x", static_cast<unsigned long>(millis()), salt);
  }
}

bool ConversationStore::list(PVector<ConversationSummary>& out, size_t maxCount) {
  out.clear();
  if (!available()) return false;
  Lock lock(bus_);
  File dir = SD.open(kDirectory);
  if (!dir || !dir.isDirectory()) return false;
  JsonDocument doc(PsramJsonAllocator::instance());
  JsonDocument filter;
  filter["id"] = true;
  filter["title"] = true;
  filter["updated"] = true;
  filter["n"] = true;
  while (true) {
    File file = dir.openNextFile();
    if (!file) break;
    const char* name = file.name();
    const size_t length = strlen(name);
    if (!file.isDirectory() && length > 6 && strcmp(name + length - 6, ".jsonl") == 0) {
      doc.clear();
      if (deserializeJson(doc, file, DeserializationOption::Filter(filter)) ==
          DeserializationError::Ok) {
        ConversationSummary summary;
        summary.id.assign(name, length - 6);
        assign(summary.title, doc["title"] | "");
        summary.updated = doc["updated"] | 0u;
        summary.messages = doc["n"] | 0u;
        out.push_back(std::move(summary));
      }
    }
    file.close();
  }
  dir.close();
  std::sort(out.begin(), out.end(), [](const ConversationSummary& a, const ConversationSummary& b) {
    if (a.updated != b.updated) return a.updated > b.updated;
    return a.id > b.id;  // ids start with the date when the clock was set
  });
  if (out.size() > maxCount) out.resize(maxCount);
  return true;
}

bool ConversationStore::load(const char* id, Conversation& out) {
  out.clear();
  if (!available()) return false;
  const PString file = path(id, ".jsonl");
  Lock lock(bus_);
  File in = SD.open(file.c_str(), FILE_READ);
  if (!in) return false;
  JsonDocument doc(PsramJsonAllocator::instance());
  if (deserializeJson(doc, in) != DeserializationError::Ok) {
    in.close();
    return false;
  }
  out.id.assign(id);
  assign(out.title, doc["title"] | "");
  out.created = doc["created"] | 0u;
  out.updated = doc["updated"] | 0u;

  while (in.available() > 0) {
    doc.clear();
    const DeserializationError error = deserializeJson(doc, in);
    if (error == DeserializationError::EmptyInput) break;
    if (error != DeserializationError::Ok) break;  // keep what was read
    ChatMessage message;
    const char* role = doc["r"] | "u";
    message.role = role[0] == 'a' ? ChatRole::kAssistant : ChatRole::kUser;
    assign(message.text, doc["t"] | "");
    message.time = doc["ts"] | 0u;
    assign(message.provider, doc["p"] | "");
    assign(message.model, doc["m"] | "");
    assign(message.notice, doc["n"] | "");
    message.excluded = (doc["x"] | 0) != 0;
    message.inputTokens = doc["in"] | 0u;
    message.outputTokens = doc["out"] | 0u;
    assign(message.context, doc["c"] | "");
    for (JsonObjectConst c : doc["k"].as<JsonArrayConst>()) {
      ToolCall call;
      assign(call.id, c["i"] | "");
      assign(call.name, c["n"] | "");
      assign(call.input, c["a"] | "");
      assign(call.label, c["l"] | "");
      assign(call.result, c["o"] | "");
      assign(call.image.path, c["g"]["p"] | "");
      assign(call.image.mime, c["g"]["m"] | "");
      call.image.size = c["g"]["s"] | 0u;
      call.failed = (c["f"] | 0) != 0;
      call.done = (c["d"] | 0) != 0;
      message.calls.push_back(std::move(call));
    }
    if (!doc["b"].isNull()) {
      PStringWriter writer(message.blocks);
      serializeJson(doc["b"], writer);
    }
    JsonArrayConst attachments = doc["a"];
    for (JsonObjectConst a : attachments) {
      ChatAttachment attachment;
      assign(attachment.path, a["p"] | "");
      assign(attachment.name, a["n"] | "");
      assign(attachment.mime, a["m"] | "");
      attachment.size = a["s"] | 0u;
      message.attachments.push_back(std::move(attachment));
    }
    out.messages.push_back(std::move(message));
    esp_task_wdt_reset();  // long histories load inside one loop pass (HealthMonitor watchdog)
  }
  in.close();
  return true;
}

bool ConversationStore::save(Conversation& conversation) {
  if (!available()) return false;
  if (conversation.id.empty()) {
    char id[32];
    newId(id, sizeof(id));
    conversation.id.assign(id);
  }
  const PString temp = path(conversation.id.c_str(), ".tmp");
  const PString final = path(conversation.id.c_str(), ".jsonl");

  Lock lock(bus_);
  File out = SD.open(temp.c_str(), FILE_WRITE);
  if (!out) return false;
  FileSink sink(out);

  sink.write("{\"v\":1");
  writeField(sink, "id", conversation.id);
  writeField(sink, "title", conversation.title);
  writeNumber(sink, "created", conversation.created);
  writeNumber(sink, "updated", conversation.updated);
  writeNumber(sink, "n", static_cast<uint32_t>(conversation.messages.size()));
  sink.write("}\n");

  for (const ChatMessage& m : conversation.messages) {
    sink.write(m.role == ChatRole::kAssistant ? "{\"r\":\"a\"" : "{\"r\":\"u\"");
    writeField(sink, "t", m.text);
    if (m.time != 0) writeNumber(sink, "ts", m.time);
    if (!m.provider.empty()) writeField(sink, "p", m.provider);
    if (!m.model.empty()) writeField(sink, "m", m.model);
    if (!m.notice.empty()) writeField(sink, "n", m.notice);
    if (m.excluded) sink.write(",\"x\":1");
    if (m.inputTokens != 0) writeNumber(sink, "in", m.inputTokens);
    if (m.outputTokens != 0) writeNumber(sink, "out", m.outputTokens);
    if (!m.context.empty()) writeField(sink, "c", m.context);
    if (!m.calls.empty()) {
      sink.write(",\"k\":[");
      for (size_t i = 0; i < m.calls.size(); ++i) {
        const ToolCall& call = m.calls[i];
        sink.write(i == 0 ? "{\"n\":" : ",{\"n\":");
        sink.jsonString(call.name.data(), call.name.size());
        if (!call.id.empty()) writeField(sink, "i", call.id);
        writeField(sink, "a", call.input);
        writeField(sink, "l", call.label);
        writeField(sink, "o", call.result);
        if (!call.image.path.empty()) {
          sink.write(",\"g\":{\"p\":");
          sink.jsonString(call.image.path.data(), call.image.path.size());
          writeField(sink, "m", call.image.mime);
          writeNumber(sink, "s", call.image.size);
          sink.write("}");
        }
        if (call.failed) sink.write(",\"f\":1");
        if (call.done) sink.write(",\"d\":1");
        sink.write("}");
      }
      sink.write("]");
    }
    if (!m.blocks.empty()) {
      sink.write(",\"b\":");
      sink.write(m.blocks.data(), m.blocks.size());
    }
    if (!m.attachments.empty()) {
      sink.write(",\"a\":[");
      for (size_t i = 0; i < m.attachments.size(); ++i) {
        const ChatAttachment& a = m.attachments[i];
        sink.write(i == 0 ? "{\"p\":" : ",{\"p\":");
        sink.jsonString(a.path.data(), a.path.size());
        writeField(sink, "n", a.name);
        writeField(sink, "m", a.mime);
        writeNumber(sink, "s", a.size);
        sink.write("}");
      }
      sink.write("]");
    }
    sink.write("}\n");
  }
  out.close();
  if (sink.failed()) {
    SD.remove(temp.c_str());
    return false;
  }
  if (SD.exists(final.c_str())) SD.remove(final.c_str());
  return SD.rename(temp.c_str(), final.c_str());
}

bool ConversationStore::remove(const char* id) {
  if (!available()) return false;
  const PString file = path(id, ".jsonl");
  Lock lock(bus_);
  PVector<PString> images;
  File in = SD.open(file.c_str(), FILE_READ);
  if (in) {
    JsonDocument filter;
    filter["k"][0]["g"]["p"] = true;
    JsonDocument doc(PsramJsonAllocator::instance());
    while (in.available() > 0 &&
           deserializeJson(doc, in, DeserializationOption::Filter(filter)) == DeserializationError::Ok) {
      for (JsonObjectConst c : doc["k"].as<JsonArrayConst>()) {
        const char* image = c["g"]["p"] | "";
        const size_t folder = strlen(kImages);
        // Only what the board saved itself, never a file of the person.
        if (strncmp(image, kImages, folder) == 0 && image[folder] == '/' && strstr(image, "..") == nullptr) {
          images.push_back(PString(image));
        }
      }
      esp_task_wdt_reset();
    }
    in.close();
  }
  if (!SD.remove(file.c_str())) return false;
  for (const PString& image : images) SD.remove(image.c_str());
  return true;
}
