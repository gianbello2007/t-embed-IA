#include "ai/GeminiProvider.h"

#include "agent/ToolSpecs.h"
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

// Gemini 3 refuses the calls of the current turn without the signature it
// gave them.  This value, from Google's documentation, stands for a call that
// came from another model.
constexpr const char* kForeignSignature = "skip_thought_signature_validator";

// `text`: "args" of a call, always an object.
void writeArgs(BodySink& sink, const PString& input) {
  agent::JsonArgs args;
  if (!input.empty() && args.parse(input)) {
    sink.write(input.data(), input.size());
  } else {
    sink.write("{}");
  }
}

void writeCallId(BodySink& sink, const ChatMessage& m, const ToolCall& call) {
  if (m.provider != "gemini" || call.id.empty()) return;
  sink.write(",\"id\":");
  sink.jsonString(call.id.data(), call.id.size());
}

void writeCalls(BodySink& sink, const ChatMessage& m, bool first) {
  for (size_t i = 0; i < m.calls.size(); ++i) {
    if (!first || i > 0) sink.write(",");
    sink.write("{\"functionCall\":{\"name\":");
    sink.jsonString(m.calls[i].name.data(), m.calls[i].name.size());
    writeCallId(sink, m, m.calls[i]);
    sink.write(",\"args\":");
    writeArgs(sink, m.calls[i].input);
    sink.write("}");
    if (i == 0) {
      sink.write(",\"thoughtSignature\":");
      sink.jsonString(kForeignSignature);
    }
    sink.write("}");
  }
}

void writeInline(BodySink& sink, const ChatAttachment& a) {
  sink.write("{\"inlineData\":{\"mimeType\":");
  sink.jsonString(a.mime.data(), a.mime.size());
  sink.write(",\"data\":\"");
  sink.base64File(a.path.c_str(), a.size);
  sink.write("\"}}");
}

void writeResults(BodySink& sink, const ChatMessage& m, const AiRequestSettings& settings) {
  for (size_t i = 0; i < m.calls.size(); ++i) {
    const ToolCall& call = m.calls[i];
    if (i > 0) sink.write(",");
    sink.write("{\"functionResponse\":{\"name\":");
    sink.jsonString(call.name.data(), call.name.size());
    writeCallId(sink, m, call);
    sink.write(call.failed || !call.done ? ",\"response\":{\"error\":" : ",\"response\":{\"result\":");
    sink.jsonString(toolResult(call));
    sink.write("}");
    if (const ChatAttachment* image = toolImage(call, settings)) {
      sink.write(",\"parts\":[");
      writeInline(sink, *image);
      sink.write("]");
    }
    sink.write("}}");
  }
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
        writeInline(sink, a);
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
  for (const PString* text : {&m.context, &m.text}) {
    if (text->empty()) continue;
    separator();
    textPart(sink, text->data(), text->size());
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
  if (reason == "MALFORMED_FUNCTION_CALL" || reason == "UNEXPECTED_TOOL_CALL" || reason == "TOO_MANY_TOOL_CALLS") {
    return "O Gemini se atrapalhou ao usar uma função do aparelho. Tente de novo.";
  }
  if (reason == "MISSING_THOUGHT_SIGNATURE") return "O Gemini perdeu o fio do raciocínio. Tente de novo.";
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
  sink.write("]}");
  if (settings.tools) {
    PString tools;
    agent::geminiTools(tools, settings.webSearch);
    sink.write(",\"tools\":");
    sink.write(tools.data(), tools.size());
  } else if (settings.webSearch) {
    sink.write(",\"tools\":[{\"googleSearch\":{}}]");
  }
  sink.write(",\"contents\":[");
  bool open = false;
  bool firstTurn = true;
  ChatRole last = ChatRole::kUser;
  size_t inTurn = 0;
  auto turn = [&](ChatRole role) {
    if (open && role == last) return;
    if (open) sink.write("]}");
    sink.write(firstTurn ? "" : ",");
    sink.write(role == ChatRole::kUser ? "{\"role\":\"user\",\"parts\":[" : "{\"role\":\"model\",\"parts\":[");
    open = true;
    firstTurn = false;
    last = role;
    inTurn = 0;
  };
  for (size_t index = settings.firstMessage; index < conversation.messages.size(); ++index) {
    const ChatMessage& m = conversation.messages[index];
    if (m.excluded) continue;
    if (m.role == ChatRole::kUser ? m.text.empty() && m.attachments.empty() : m.text.empty() && m.calls.empty()) continue;
    turn(m.role);
    if (m.role == ChatRole::kAssistant && !settings.compat && (m.calls.empty() || settings.tools) &&
        m.provider == "gemini" && m.blocks.size() > 2) {
      // As it came, with the signatures.
      if (inTurn > 0) sink.write(",");
      sink.write(m.blocks.data() + 1, m.blocks.size() - 2);
      ++inTurn;
    } else {
      inTurn += writeParts(sink, m, inTurn == 0);
      if (!m.calls.empty() && settings.tools) {
        writeCalls(sink, m, inTurn == 0);
        inTurn += m.calls.size();
      } else if (!m.calls.empty()) {
        if (inTurn > 0) sink.write(",");
        const PString done = callsAsText(m);
        textPart(sink, done.data(), done.size());
        ++inTurn;
      }
    }
    if (!m.calls.empty() && settings.tools) {
      turn(ChatRole::kUser);
      writeResults(sink, m, settings);
      inTurn += m.calls.size();
    }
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
  parts_.clear();
  openText_.clear();
  signed_ = false;
  sources_.clear();
}

void GeminiProvider::addText(const char* text, size_t length) { openText_.append(text, length); }

void GeminiProvider::closeText() {
  if (openText_.empty()) return;
  if (!parts_.empty()) parts_ += ',';
  PStringSink sink(parts_);
  textPart(sink, openText_.data(), openText_.size());
  openText_.clear();
}

bool GeminiProvider::onEvent(const PString&, const PString& data, AiReply& reply,
                             const DeltaFn& delta) {
  if (data.empty()) return true;
  JsonDocument filter;
  filter["candidates"][0]["content"]["parts"][0]["functionCall"] = true;
  filter["candidates"][0]["content"]["parts"][0]["thoughtSignature"] = true;
  filter["candidates"][0]["groundingMetadata"]["groundingChunks"][0]["web"]["title"] = true;
  filter["candidates"][0]["groundingMetadata"]["groundingChunks"][0]["web"]["uri"] = true;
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
  if (deserializeJson(doc, data.data(), data.size(), DeserializationOption::Filter(filter)) != DeserializationError::Ok) {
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
    JsonObjectConst function = part["functionCall"];
    if (!function.isNull() || !part["thoughtSignature"].isNull()) {
      // Goes back exactly as it came (the signature is tied to its part).
      closeText();
      if (!parts_.empty()) parts_ += ',';
      PStringWriter writer(parts_);
      serializeJson(part, writer);
      signed_ = signed_ || !part["thoughtSignature"].isNull();
    } else {
      addText(text, length);
    }
    if (!function.isNull()) {
      ToolCall call;
      copy(call.id, function["id"] | "");
      copy(call.name, function["name"] | "");
      if (!function["args"].isNull()) {
        PStringWriter input(call.input);
        serializeJson(function["args"], input);
      }
      reply.calls.push_back(std::move(call));
    }
    if (length == 0) continue;
    reply.text.append(text, length);
    if (delta) delta(text, length);
  }
  for (JsonObjectConst chunk : candidate["groundingMetadata"]["groundingChunks"].as<JsonArrayConst>()) {
    // The address is a redirect of Google's; the title names the site.
    const char* title = chunk["web"]["title"] | "";
    sources_.push_back(title[0] != '\0' ? PString(title) : hostOf(chunk["web"]["uri"] | ""));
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
  closeText();
  if (signed_ || !reply.calls.empty()) {
    reply.blocks.assign("[");
    reply.blocks += parts_;
    reply.blocks += ']';
  }
  parts_.clear();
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
    return;
  }
  reply.runCalls = !reply.calls.empty();
  appendSources(reply, sources_);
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
  // A signature that is not accepted any more: once more without them.
  return status == 400 && !settings.compat && containsIgnoreCase(message, "signature");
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
