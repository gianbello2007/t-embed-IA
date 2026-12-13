#include "ai/ClaudeProvider.h"

#include "core/JsonAlloc.h"

namespace {
constexpr const char* kApiVersion = "2023-06-01";
constexpr const char* kFallbackBeta = "server-side-fallback-2026-07-01";

bool startsWith(const char* text, const char* prefix) {
  return strncmp(text, prefix, strlen(prefix)) == 0;
}

bool isImage(const PString& mime) {
  return mime == "image/jpeg" || mime == "image/png" || mime == "image/gif" ||
         mime == "image/webp";
}

void writeSource(BodySink& sink, const ChatAttachment& a, const char* type) {
  sink.write("{\"type\":\"");
  sink.write(type);
  sink.write("\",\"source\":{\"type\":\"base64\",\"media_type\":");
  sink.jsonString(a.mime.data(), a.mime.size());
  sink.write(",\"data\":\"");
  sink.base64File(a.path.c_str(), a.size);
  sink.write("\"}}");
}

// Writes the content blocks of one user message; returns how many it wrote.
size_t writeUserContent(BodySink& sink, const ChatMessage& m, bool first) {
  size_t written = 0;
  auto separator = [&]() {
    if (!first || written > 0) sink.write(",");
  };
  for (const ChatAttachment& a : m.attachments) {
    if (isImage(a.mime)) {
      separator();
      writeSource(sink, a, "image");
    } else if (a.mime == "application/pdf") {
      separator();
      writeSource(sink, a, "document");
    } else if (a.isText()) {
      separator();
      sink.write("{\"type\":\"document\",\"source\":{\"type\":\"text\",\"media_type\":\"text/plain\",\"data\":");
      sink.jsonFile(a.path.c_str(), a.size);
      sink.write("},\"title\":");
      sink.jsonString(a.name.data(), a.name.size());
      sink.write("}");
    } else {
      continue;
    }
    ++written;
  }
  if (!m.text.empty()) {
    separator();
    sink.write("{\"type\":\"text\",\"text\":");
    sink.jsonString(m.text.data(), m.text.size());
    sink.write("}");
    ++written;
  }
  return written;
}

size_t writeAssistantContent(BodySink& sink, const ChatMessage& m, bool first, bool compat) {
  const bool replay = !compat && m.provider == "claude" && m.blocks.size() > 2 &&
                      m.blocks.front() == '[' && m.blocks.back() == ']';
  if (replay) {
    if (!first) sink.write(",");
    sink.write(m.blocks.data() + 1, m.blocks.size() - 2);
    return 1;
  }
  if (m.text.empty()) return 0;
  if (!first) sink.write(",");
  sink.write("{\"type\":\"text\",\"text\":");
  sink.jsonString(m.text.data(), m.text.size());
  sink.write("}");
  return 1;
}

void copy(PString& target, const char* value) {
  target.assign(value != nullptr ? value : "");
}
}  // namespace

bool ClaudeProvider::supportsEffort(const char* model) {
  return startsWith(model, "claude-opus-5") || startsWith(model, "claude-sonnet-5") ||
         startsWith(model, "claude-haiku-5") || startsWith(model, "claude-fable-5") ||
         startsWith(model, "claude-opus-4-5") || startsWith(model, "claude-opus-4-6") ||
         startsWith(model, "claude-opus-4-7") || startsWith(model, "claude-opus-4-8") ||
         startsWith(model, "claude-sonnet-4-6");
}

bool ClaudeProvider::supportsFallback(const char* model) {
  return startsWith(model, "claude-opus-5") || startsWith(model, "claude-fable-5") ||
         strcmp(model, "claude-sonnet-5-5") == 0;
}

size_t ClaudeProvider::chatHeaders(HttpHeader* out, const char* key,
                                   const AiRequestSettings& settings) const {
  size_t count = authHeaders(out, key);
  out[count++] = {"content-type", "application/json"};
  out[count++] = {"accept", "text/event-stream"};
  if (settings.fallback && !settings.compat && supportsFallback(settings.model.c_str())) {
    out[count++] = {"anthropic-beta", kFallbackBeta};
  }
  return count;
}

size_t ClaudeProvider::authHeaders(HttpHeader* out, const char* key) const {
  out[0] = {"x-api-key", key};
  out[1] = {"anthropic-version", kApiVersion};
  return 2;
}

void ClaudeProvider::writeChat(BodySink& sink, const Conversation& conversation,
                               const AiRequestSettings& settings) const {
  char number[16];
  sink.write("{\"model\":");
  sink.jsonString(settings.model.data(), settings.model.size());
  snprintf(number, sizeof(number), "%u", settings.maxTokens);
  sink.write(",\"max_tokens\":");
  sink.write(number);
  sink.write(",\"stream\":true,\"system\":");
  sink.jsonString(settings.system.data(), settings.system.size());
  if (!settings.compat && supportsEffort(settings.model.c_str())) {
    sink.write(",\"output_config\":{\"effort\":\"");
    sink.write(AiConfig::effortValue(settings.effort));
    sink.write("\"}");
  }
  if (settings.fallback && !settings.compat && supportsFallback(settings.model.c_str())) {
    sink.write(",\"fallbacks\":\"default\"");
  }
  sink.write(",\"messages\":[");
  bool open = false;
  bool firstTurn = true;
  ChatRole last = ChatRole::kUser;
  size_t inTurn = 0;
  for (size_t index = settings.firstMessage; index < conversation.messages.size(); ++index) {
    const ChatMessage& m = conversation.messages[index];
    if (m.excluded) continue;
    if (m.role == ChatRole::kUser && m.text.empty() && m.attachments.empty()) continue;
    if (m.role == ChatRole::kAssistant && m.text.empty() && m.blocks.empty()) continue;
    if (!open || m.role != last) {
      if (open) sink.write("]}");
      sink.write(firstTurn ? "" : ",");
      sink.write(m.role == ChatRole::kUser ? "{\"role\":\"user\",\"content\":["
                                           : "{\"role\":\"assistant\",\"content\":[");
      open = true;
      firstTurn = false;
      last = m.role;
      inTurn = 0;
    }
    inTurn += m.role == ChatRole::kUser ? writeUserContent(sink, m, inTurn == 0)
                                        : writeAssistantContent(sink, m, inTurn == 0, settings.compat);
  }
  if (open) sink.write("]}");
  sink.write("]}");
}

void ClaudeProvider::beginStream(const AiRequestSettings& settings) {
  blocks_.clear();
  requested_ = settings.model;
}

bool ClaudeProvider::onEvent(const String& event, const String& data, AiReply& reply,
                             const DeltaFn& delta) {
  if (data.length() == 0 || event == "ping") return true;
  JsonDocument doc(PsramJsonAllocator::instance());
  if (deserializeJson(doc, data) != DeserializationError::Ok) return true;
  const char* type = doc["type"] | "";

  if (strcmp(type, "content_block_delta") == 0) {
    const size_t index = doc["index"] | 0u;
    if (index >= blocks_.size()) return true;
    Block& block = blocks_[index];
    JsonObjectConst d = doc["delta"];
    const char* kind = d["type"] | "";
    if (strcmp(kind, "text_delta") == 0) {
      const char* text = d["text"] | "";
      const size_t length = strlen(text);
      block.text.append(text, length);
      reply.text.append(text, length);
      if (delta) delta(text, length);
    } else if (strcmp(kind, "thinking_delta") == 0) {
      block.text.append(d["thinking"] | "");
    } else if (strcmp(kind, "signature_delta") == 0) {
      block.signature.append(d["signature"] | "");
    }
    return true;
  }

  if (strcmp(type, "content_block_start") == 0) {
    const size_t index = doc["index"] | 0u;
    if (index > 64) return true;
    if (blocks_.size() <= index) blocks_.resize(index + 1);
    Block& block = blocks_[index];
    JsonObjectConst content = doc["content_block"];
    const char* kind = content["type"] | "";
    if (strcmp(kind, "text") == 0) {
      block.kind = Kind::kText;
      copy(block.text, content["text"] | "");
      if (!block.text.empty()) {
        reply.text += block.text;
        if (delta) delta(block.text.data(), block.text.size());
      }
    } else if (strcmp(kind, "thinking") == 0) {
      block.kind = Kind::kThinking;
      copy(block.text, content["thinking"] | "");
      copy(block.signature, content["signature"] | "");
    } else {
      // redacted_thinking, fallback and anything newer: keep verbatim.
      block.kind = Kind::kRaw;
      block.fallback = strcmp(kind, "fallback") == 0;
      PStringWriter writer(block.raw);
      serializeJson(content, writer);
    }
    return true;
  }

  if (strcmp(type, "message_start") == 0) {
    JsonObjectConst message = doc["message"];
    copy(reply.model, message["model"] | "");
    JsonObjectConst usage = message["usage"];
    reply.inputTokens = (usage["input_tokens"] | 0u) + (usage["cache_read_input_tokens"] | 0u) +
                        (usage["cache_creation_input_tokens"] | 0u);
    return true;
  }

  if (strcmp(type, "message_delta") == 0) {
    JsonObjectConst d = doc["delta"];
    if (!d["stop_reason"].isNull()) copy(reply.stopReason, d["stop_reason"] | "");
    if (reply.stopReason == "refusal") {
      reply.refused = true;
      const char* category = d["stop_details"]["category"] | "";
      reply.notice.assign("O modelo recusou responder (filtro de segurança");
      if (category[0] != '\0') {
        reply.notice += ": ";
        reply.notice += category;
      }
      reply.notice += ").";
    }
    JsonObjectConst usage = doc["usage"];
    if (!usage["output_tokens"].isNull()) reply.outputTokens = usage["output_tokens"] | 0u;
    return true;
  }

  if (strcmp(type, "error") == 0) {
    const char* kind = doc["error"]["type"] | "";
    const char* message = doc["error"]["message"] | "erro desconhecido";
    if (strcmp(kind, "overloaded_error") == 0) {
      reply.error.assign("Servidores da Anthropic sobrecarregados. Tente de novo em instantes.");
    } else {
      reply.error.assign("Erro durante a resposta: ");
      reply.error += message;
    }
    return false;
  }
  return true;  // message_stop, content_block_stop and unknown events
}

void ClaudeProvider::endStream(AiReply& reply) {
  if (!reply.model.empty() && reply.model != requested_) {
    reply.notice.assign("Respondido por ");
    reply.notice += reply.model;
    reply.notice += " (fallback).";
  }
  if (reply.stopReason == "max_tokens" || reply.stopReason == "model_context_window_exceeded") {
    reply.truncated = true;
    reply.notice.assign(reply.text.empty()
                            ? "O limite de tokens acabou antes da resposta. Aumente o tamanho máximo em Configurações → IA."
                            : "Resposta cortada no limite de tokens.");
  }

  // After a mid-output fallback, thinking blocks before the last fallback
  // block are not echoed back; the fallback block stays where it appeared.
  int lastFallback = -1;
  for (size_t i = 0; i < blocks_.size(); ++i) {
    if (blocks_[i].fallback) lastFallback = static_cast<int>(i);
  }
  reply.blocks.clear();
  PStringSink sink(reply.blocks);
  sink.write("[");
  bool first = true;
  for (size_t i = 0; i < blocks_.size(); ++i) {
    const Block& block = blocks_[i];
    const bool thinkingLike =
        block.kind == Kind::kThinking ||
        (block.kind == Kind::kRaw && block.raw.find("\"redacted_thinking\"") != PString::npos);
    if (thinkingLike && static_cast<int>(i) < lastFallback) continue;
    if (block.kind == Kind::kText && block.text.empty()) continue;
    if (block.kind == Kind::kRaw && block.raw.empty()) continue;
    if (!first) sink.write(",");
    first = false;
    switch (block.kind) {
      case Kind::kText:
        sink.write("{\"type\":\"text\",\"text\":");
        sink.jsonString(block.text.data(), block.text.size());
        sink.write("}");
        break;
      case Kind::kThinking:
        sink.write("{\"type\":\"thinking\",\"thinking\":");
        sink.jsonString(block.text.data(), block.text.size());
        sink.write(",\"signature\":");
        sink.jsonString(block.signature.data(), block.signature.size());
        sink.write("}");
        break;
      case Kind::kRaw:
        sink.write(block.raw.data(), block.raw.size());
        break;
    }
  }
  sink.write("]");
  if (first) reply.blocks.clear();
  blocks_.clear();
}

bool ClaudeProvider::describeError(int status, const String& body,
                                   const AiRequestSettings& settings, AiReply& reply) const {
  JsonDocument doc(PsramJsonAllocator::instance());
  const char* message = "";
  if (deserializeJson(doc, body) == DeserializationError::Ok) {
    message = doc["error"]["message"] | "";
  }
  switch (status) {
    case 401:
      reply.error.assign("Chave da Anthropic inválida ou revogada. Confira em Configurações → IA.");
      return false;
    case 403:
      reply.error.assign("A chave não tem permissão para este recurso.");
      break;
    case 404:
      reply.error.assign("Modelo não encontrado: ");
      reply.error += settings.model;
      return false;
    case 413:
      reply.error.assign("Pedido grande demais (anexos?).");
      return false;
    case 429:
      reply.error.assign("Limite de uso da conta atingido. Tente de novo em instantes.");
      return false;
    case 500:
      reply.error.assign("Erro interno da Anthropic. Tente de novo.");
      return false;
    case 529:
      reply.error.assign("Servidores da Anthropic sobrecarregados. Tente de novo em instantes.");
      return false;
    default: {
      char prefix[48];
      snprintf(prefix, sizeof(prefix), "Erro HTTP %d", status);
      reply.error.assign(prefix);
      break;
    }
  }
  if (message[0] != '\0') {
    reply.error += ": ";
    reply.error += message;
  }
  // A 400 about replayed blocks or beta fields: retry once without them.
  return status == 400 && !settings.compat &&
         (containsIgnoreCase(message, "thinking") || containsIgnoreCase(message, "signature") ||
          containsIgnoreCase(message, "fallback") || containsIgnoreCase(message, "beta") ||
          containsIgnoreCase(message, "block") || containsIgnoreCase(message, "effort") ||
          containsIgnoreCase(message, "output_config"));
}

String ClaudeProvider::modelsPath(const String& pageToken) const {
  String path = "/v1/models?limit=100";
  if (pageToken.length() > 0) {
    path += "&after_id=";
    path += pageToken;
  }
  return path;
}

String ClaudeProvider::parseModels(Stream& body, PVector<AiModelInfo>& out) const {
  JsonDocument filter;
  filter["data"][0]["id"] = true;
  filter["data"][0]["display_name"] = true;
  filter["has_more"] = true;
  filter["last_id"] = true;
  JsonDocument doc(PsramJsonAllocator::instance());
  if (deserializeJson(doc, body, DeserializationOption::Filter(filter)) != DeserializationError::Ok) {
    return "";
  }
  for (JsonObjectConst model : doc["data"].as<JsonArrayConst>()) {
    AiModelInfo info;
    copy(info.id, model["id"] | "");
    copy(info.label, model["display_name"] | "");
    if (!info.id.empty()) out.push_back(std::move(info));
  }
  if (doc["has_more"] | false) return String(doc["last_id"] | "");
  return "";
}
