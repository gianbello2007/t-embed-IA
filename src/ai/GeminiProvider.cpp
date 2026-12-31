#include "ai/GeminiProvider.h"

#include "core/JsonAlloc.h"

namespace {
bool geminiInline(const PString& mime) {
  // Image, PDF and audio types the Gemini API accepts inline.
  return mime == "image/jpeg" || mime == "image/png" || mime == "image/webp" ||
         mime == "application/pdf" || mime == "audio/wav" || mime == "audio/mpeg";
}

void textPart(BodySink& sink, const char* text, size_t length) {
  sink.write("{\"text\":");
  sink.jsonString(text, length);
  sink.write("}");
}

size_t writeParts(BodySink& sink, const ChatMessage& m, bool first) {
  size_t written = 0;
  auto separator = [&]() {
    if (!first || written > 0) sink.write(",");
  };
  if (m.role == ChatRole::kUser) {
    for (const ChatAttachment& a : m.attachments) {
      separator();
      if (geminiInline(a.mime)) {
        sink.write("{\"inlineData\":{\"mimeType\":");
        sink.jsonString(a.mime.data(), a.mime.size());
        sink.write(",\"data\":\"");
        sink.base64File(a.path.c_str(), a.size);
        sink.write("\"}}");
      } else if (a.isText()) {
        PString header("Arquivo anexado: ");
        header += a.name;
        textPart(sink, header.data(), header.size());
        sink.write(",{\"text\":");
        sink.jsonFile(a.path.c_str(), a.size);
        sink.write("}");
      } else {
        PString note("[Anexo omitido, formato não aceito pelo Gemini: ");
        note += a.name;
        note += "]";
        textPart(sink, note.data(), note.size());
      }
      ++written;
    }
  }
  if (!m.text.empty()) {
    separator();
    textPart(sink, m.text.data(), m.text.size());
    ++written;
  }
  return written;
}

void copy(PString& target, const char* value) {
  target.assign(value != nullptr ? value : "");
}

const char* finishMessage(const PString& reason) {
  if (reason == "SAFETY" || reason == "IMAGE_SAFETY") return "Resposta bloqueada pelo filtro de segurança do Google.";
  if (reason == "RECITATION") return "Resposta interrompida: trecho parecido demais com conteúdo protegido.";
  if (reason == "PROHIBITED_CONTENT" || reason == "BLOCKLIST" || reason == "SPII") {
    return "Resposta bloqueada pela política de conteúdo do Google.";
  }
  if (reason == "LANGUAGE") return "Idioma não suportado pelo modelo.";
  return nullptr;
}
}  // namespace

const char* const GeminiProvider::kSpeechModels[] = {"gemini-3.8-flash-tts", "gemini-3.8-flash-lite-tts",
                                                     "gemini-3.1-flash-tts-preview"};
const uint8_t GeminiProvider::kSpeechModelCount = sizeof(kSpeechModels) / sizeof(kSpeechModels[0]);
const char* const GeminiProvider::kLiveModels[] = {"gemini-3.8-live", "gemini-3.1-flash-live-preview"};
const uint8_t GeminiProvider::kLiveModelCount = sizeof(kLiveModels) / sizeof(kLiveModels[0]);

String GeminiProvider::chatPath(const AiRequestSettings& settings) const {
  String path = "/v1beta/models/";
  path += settings.model.c_str();
  path += ":streamGenerateContent?alt=sse";
  return path;
}

size_t GeminiProvider::authHeaders(HttpHeader* out, const char* key) const {
  out[0] = {"x-goog-api-key", key};
  return 1;
}

size_t GeminiProvider::chatHeaders(HttpHeader* out, const char* key,
                                   const AiRequestSettings&) const {
  size_t count = authHeaders(out, key);
  out[count++] = {"content-type", "application/json"};
  out[count++] = {"accept", "text/event-stream"};
  return count;
}

void GeminiProvider::writeChat(BodySink& sink, const Conversation& conversation,
                               const AiRequestSettings& settings) const {
  sink.write("{\"systemInstruction\":{\"parts\":[");
  textPart(sink, settings.system.data(), settings.system.size());
  sink.write("]},\"contents\":[");
  bool open = false;
  bool firstTurn = true;
  ChatRole last = ChatRole::kUser;
  size_t inTurn = 0;
  for (size_t index = settings.firstMessage; index < conversation.messages.size(); ++index) {
    const ChatMessage& m = conversation.messages[index];
    if (m.excluded) continue;
    if (m.text.empty() && (m.role == ChatRole::kAssistant || m.attachments.empty())) continue;
    if (!open || m.role != last) {
      if (open) sink.write("]}");
      sink.write(firstTurn ? "" : ",");
      sink.write(m.role == ChatRole::kUser ? "{\"role\":\"user\",\"parts\":["
                                           : "{\"role\":\"model\",\"parts\":[");
      open = true;
      firstTurn = false;
      last = m.role;
      inTurn = 0;
    }
    inTurn += writeParts(sink, m, inTurn == 0);
  }
  if (open) sink.write("]}");
  char config[64];
  snprintf(config, sizeof(config), "],\"generationConfig\":{\"maxOutputTokens\":%u}}",
           settings.maxTokens);
  sink.write(config);
}

void GeminiProvider::beginStream(const AiRequestSettings&) {
  finishReason_.clear();
  blockReason_.clear();
}

bool GeminiProvider::onEvent(const String&, const String& data, AiReply& reply,
                             const DeltaFn& delta) {
  if (data.length() == 0) return true;
  JsonDocument filter;
  filter["candidates"][0]["content"]["parts"][0]["text"] = true;
  filter["candidates"][0]["content"]["parts"][0]["thought"] = true;
  filter["candidates"][0]["finishReason"] = true;
  filter["usageMetadata"]["promptTokenCount"] = true;
  filter["usageMetadata"]["candidatesTokenCount"] = true;
  filter["usageMetadata"]["thoughtsTokenCount"] = true;
  filter["modelVersion"] = true;
  filter["promptFeedback"]["blockReason"] = true;
  filter["error"]["message"] = true;
  JsonDocument doc(PsramJsonAllocator::instance());
  if (deserializeJson(doc, data, DeserializationOption::Filter(filter)) != DeserializationError::Ok) {
    return true;
  }
  if (!doc["error"].isNull()) {
    reply.error.assign("Erro durante a resposta: ");
    reply.error += doc["error"]["message"] | "erro desconhecido";
    return false;
  }
  JsonObjectConst candidate = doc["candidates"][0];
  for (JsonObjectConst part : candidate["content"]["parts"].as<JsonArrayConst>()) {
    if (part["thought"] | false) continue;
    const char* text = part["text"] | "";
    const size_t length = strlen(text);
    if (length == 0) continue;
    reply.text.append(text, length);
    if (delta) delta(text, length);
  }
  if (!candidate["finishReason"].isNull()) copy(finishReason_, candidate["finishReason"] | "");
  if (!doc["promptFeedback"]["blockReason"].isNull()) {
    copy(blockReason_, doc["promptFeedback"]["blockReason"] | "");
  }
  if (!doc["modelVersion"].isNull()) copy(reply.model, doc["modelVersion"] | "");
  JsonObjectConst usage = doc["usageMetadata"];
  if (!usage.isNull()) {
    reply.inputTokens = usage["promptTokenCount"] | 0u;
    reply.outputTokens = (usage["candidatesTokenCount"] | 0u) + (usage["thoughtsTokenCount"] | 0u);
  }
  return true;
}

void GeminiProvider::endStream(AiReply& reply) {
  reply.stopReason = finishReason_;
  if (!blockReason_.empty()) {
    reply.refused = true;
    reply.notice.assign("O Google bloqueou o pedido (");
    reply.notice += blockReason_;
    reply.notice += ").";
    return;
  }
  if (finishReason_ == "MAX_TOKENS") {
    reply.truncated = true;
    reply.notice.assign(reply.text.empty()
                            ? "O limite de tokens acabou antes da resposta. Aumente o tamanho máximo em Configurações → IA."
                            : "Resposta cortada no limite de tokens.");
    return;
  }
  const char* message = finishMessage(finishReason_);
  if (message != nullptr) {
    reply.refused = true;
    reply.notice.assign(message);
  }
}

bool GeminiProvider::describeError(int status, const String& body,
                                   const AiRequestSettings& settings, AiReply& reply) const {
  JsonDocument doc(PsramJsonAllocator::instance());
  const char* message = "";
  const char* code = "";
  if (deserializeJson(doc, body) == DeserializationError::Ok) {
    message = doc["error"]["message"] | "";
    code = doc["error"]["status"] | "";
  }
  if (containsIgnoreCase(message, "API key not valid") || containsIgnoreCase(message, "API_KEY_INVALID")) {
    reply.error.assign("Chave do Google inválida. Confira em Configurações → IA.");
    return false;
  }
  switch (status) {
    case 403:
      reply.error.assign("A chave do Google não tem permissão (API do Gemini ativada?)");
      break;
    case 404:
      reply.error.assign("Modelo não encontrado: ");
      reply.error += settings.model;
      return false;
    case 429:
      reply.error.assign("Cota do Gemini esgotada. Tente de novo mais tarde.");
      break;
    case 500:
      reply.error.assign("Erro interno do Google. Tente de novo.");
      return false;
    case 503:
      reply.error.assign("Gemini sobrecarregado. Tente de novo em instantes.");
      return false;
    default: {
      char prefix[48];
      snprintf(prefix, sizeof(prefix), "Erro HTTP %d", status);
      reply.error.assign(prefix);
      if (code[0] != '\0') {
        reply.error += " (";
        reply.error += code;
        reply.error += ")";
      }
      break;
    }
  }
  if (message[0] != '\0') {
    reply.error += ": ";
    reply.error += message;
  }
  return false;
}

String GeminiProvider::modelsPath(const String& pageToken) const {
  String path = "/v1beta/models?pageSize=100";
  if (pageToken.length() > 0) {
    path += "&pageToken=";
    path += pageToken;
  }
  return path;
}

String GeminiProvider::parseModels(Stream& body, PVector<AiModelInfo>& out) const {
  JsonDocument filter;
  filter["models"][0]["name"] = true;
  filter["models"][0]["displayName"] = true;
  filter["models"][0]["supportedGenerationMethods"] = true;
  filter["nextPageToken"] = true;
  JsonDocument doc(PsramJsonAllocator::instance());
  if (deserializeJson(doc, body, DeserializationOption::Filter(filter)) != DeserializationError::Ok) {
    return "";
  }
  for (JsonObjectConst model : doc["models"].as<JsonArrayConst>()) {
    const char* name = model["name"] | "";
    if (strncmp(name, "models/gemini", 13) != 0) continue;
    bool chat = false;
    for (JsonVariantConst method : model["supportedGenerationMethods"].as<JsonArrayConst>()) {
      if (strcmp(method | "", "generateContent") == 0) chat = true;
    }
    if (!chat) continue;
    AiModelInfo info;
    copy(info.id, name + 7);
    copy(info.label, model["displayName"] | "");
    out.push_back(std::move(info));
  }
  return String(doc["nextPageToken"] | "");
}

String GeminiProvider::transcriptionPath(const char* model) const {
  String path = "/v1beta/models/";
  path += model;
  path += ":generateContent";
  return path;
}

void GeminiProvider::writeTranscription(BodySink& sink, const uint8_t* wav, size_t length) const {
  static const char kPrompt[] =
      "Transcreva fielmente a fala deste áudio, no idioma falado. Responda somente com a "
      "transcrição, sem comentários. Se não houver fala, responda com um texto vazio.";
  sink.write("{\"contents\":[{\"role\":\"user\",\"parts\":[");
  textPart(sink, kPrompt, strlen(kPrompt));
  sink.write(",{\"inlineData\":{\"mimeType\":\"audio/wav\",\"data\":\"");
  sink.base64(wav, length);
  sink.write("\"}}]}],\"generationConfig\":{\"maxOutputTokens\":2048}}");
}

void GeminiProvider::parseTranscription(Stream& body, PString& text, PString& error) const {
  JsonDocument filter;
  filter["candidates"][0]["content"]["parts"][0]["text"] = true;
  filter["candidates"][0]["content"]["parts"][0]["thought"] = true;
  filter["candidates"][0]["finishReason"] = true;
  filter["promptFeedback"]["blockReason"] = true;
  JsonDocument doc(PsramJsonAllocator::instance());
  if (deserializeJson(doc, body, DeserializationOption::Filter(filter)) != DeserializationError::Ok) {
    error.assign("Resposta inválida do Gemini.");
    return;
  }
  for (JsonObjectConst part : doc["candidates"][0]["content"]["parts"].as<JsonArrayConst>()) {
    if (part["thought"] | false) continue;
    text.append(part["text"] | "");
  }
  while (!text.empty() && (text.back() == '\n' || text.back() == ' ')) text.pop_back();
  if (text.empty() && !doc["promptFeedback"]["blockReason"].isNull()) {
    error.assign("O Google bloqueou o áudio.");
  }
}

String GeminiProvider::speechPath(const char* model) const {
  String path = "/v1beta/models/";
  path += model;
  path += ":streamGenerateContent?alt=sse";
  return path;
}

void GeminiProvider::writeSpeech(BodySink& sink, const PString& text, const char* voice) const {
  sink.write("{\"contents\":[{\"role\":\"user\",\"parts\":[");
  textPart(sink, text.data(), text.size());
  sink.write("]}],\"generationConfig\":{\"responseModalities\":[\"AUDIO\"],\"speechConfig\":{\"voiceConfig\":"
             "{\"prebuiltVoiceConfig\":{\"voiceName\":");
  sink.jsonString(voice);
  sink.write("}}}}}");
}

String GeminiProvider::livePath() const {
  return "/ws/google.ai.generativelanguage.v1beta.GenerativeService.BidiGenerateContent";
}
