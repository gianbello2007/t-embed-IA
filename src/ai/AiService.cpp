#include "ai/AiService.h"

#include "ai/AiConfig.h"
#include "hardware/SpiBus.h"
#include "services/WiFiService.h"

extern const uint8_t kRootCaBundle[] asm("_binary_data_cert_x509_crt_bundle_bin_start");

namespace {
constexpr uint32_t kChatIdleTimeoutMs = 120000;   // long thinking pauses
constexpr uint32_t kShortIdleTimeoutMs = 45000;   // model lists, transcription
constexpr uint32_t kTaskStack = 16384;
// Practical cap for one chat request.  Both APIs accept far more (Claude
// 128 MB, Gemini 100 MB), but uploading over the ESP32 Wi-Fi gets slow, so
// the oldest messages stop being sent beyond this size.
constexpr size_t kMaxRequestBytes = 24UL * 1024UL * 1024UL;

const char kSystemConcise[] =
    "Você é o assistente do T-Embed AI, um dispositivo de bolso com tela de 320x170 pixels. "
    "Responda no idioma do usuário (português do Brasil por padrão). Seja direto: prefira "
    "respostas curtas, parágrafos breves e listas. Use Markdown simples (títulos curtos, "
    "listas, **negrito**, `código` e blocos ```), sem tabelas largas e sem emojis. Para "
    "matemática, use notação simples ou LaTeX entre $...$.";

const char kSystemDetailed[] =
    "Você é o assistente do T-Embed AI, um dispositivo de bolso com tela de 320x170 pixels. "
    "Responda no idioma do usuário (português do Brasil por padrão). Explique com detalhes "
    "quando for útil, organizando a resposta em seções curtas. Use Markdown simples (títulos "
    "curtos, listas, **negrito**, `código` e blocos ```), sem tabelas largas e sem emojis. "
    "Para matemática, use notação simples ou LaTeX entre $...$.";

// Removes the API key from the header values once the request is out.
void wipe(HttpHeader* headers, size_t count) {
  for (size_t i = 0; i < count; ++i) {
    String& value = headers[i].value;
    if (value.length() > 0) memset(const_cast<char*>(value.c_str()), 0, value.length());
    value = "";
  }
}
}  // namespace

void AiService::begin(AiConfig& config, WiFiService& wifi, SpiBus& bus) {
  config_ = &config;
  wifi_ = &wifi;
  bus_ = &bus;
  HttpsClient::setBundle(kRootCaBundle);
  http_.setBus(&bus);
  http_.setCancelFlag(&cancel_);
  textLock_ = xSemaphoreCreateMutex();
  xTaskCreatePinnedToCore(taskEntry, "ai", kTaskStack, this, 2, &task_, 0);
}

bool AiService::busy() const {
  const State s = state_.load();
  return s == State::kConnecting || s == State::kWaiting || s == State::kStreaming;
}

bool AiService::finished() const {
  const State s = state_.load();
  return s == State::kDone || s == State::kFailed || s == State::kCancelled;
}

const char* AiService::stateLabel(State state) {
  switch (state) {
    case State::kIdle:
      return "pronto";
    case State::kConnecting:
      return "conectando…";
    case State::kWaiting:
      return "pensando…";
    case State::kStreaming:
      return "escrevendo…";
    case State::kDone:
      return "concluído";
    case State::kFailed:
      return "falhou";
    case State::kCancelled:
      return "cancelado";
  }
  return "";
}

AiProvider& AiService::provider(AiProviderId id) {
  if (id == AiProviderId::kGemini) return gemini_;
  return claude_;
}

void AiService::systemPrompt(PString& out) const {
  out.assign(config_->prefs().style == 1 ? kSystemDetailed : kSystemConcise);
}

bool AiService::prepare(Job job, AiProviderId id) {
  if (task_ == nullptr || busy()) return false;
  reply_.clear();
  models_.clear();
  {
    xSemaphoreTake(textLock_, portMAX_DELAY);
    incoming_.clear();
    xSemaphoreGive(textLock_);
  }
  firstTokenAt_ = 0;
  job_ = job;
  settings_ = AiRequestSettings{};
  settings_.provider = id;
  settings_.model.assign(config_->model(id));
  if (!wifi_->connected()) {
    reply_.error.assign("Sem Wi-Fi. Conecte-se em Configurações → Wi-Fi.");
    state_ = State::kFailed;
    return false;
  }
  if (!config_->hasKey(id)) {
    reply_.error.assign(id == AiProviderId::kClaude
                            ? "Configure a chave da Anthropic em Configurações → IA."
                            : "Configure a chave do Google em Configurações → IA.");
    state_ = State::kFailed;
    return false;
  }
  return true;
}

bool AiService::startChat(const Conversation& conversation, const char* system) {
  const AiProviderId id = config_->prefs().provider;
  if (!prepare(Job::kChat, id)) return false;
  const AiPreferences& prefs = config_->prefs();
  settings_.maxTokens = prefs.maxTokens;
  settings_.effort = prefs.effort;
  settings_.fallback = prefs.fallback;
  if (system != nullptr) {
    settings_.system.assign(system);
  } else {
    systemPrompt(settings_.system);
  }
  conversation_ = &conversation;
  cancel_ = false;
  startedAt_ = millis();
  state_ = State::kConnecting;
  xTaskNotifyGive(task_);
  return true;
}

bool AiService::startTranscription(const uint8_t* wav, size_t length) {
  if (!prepare(Job::kTranscribe, AiProviderId::kGemini)) {
    if (!config_->hasKey(AiProviderId::kGemini) && wifi_->connected()) {
      reply_.error.assign("A transcrição de voz usa o Gemini: configure a chave do Google.");
    }
    return false;
  }
  wav_ = wav;
  wavLength_ = length;
  cancel_ = false;
  startedAt_ = millis();
  state_ = State::kConnecting;
  xTaskNotifyGive(task_);
  return true;
}

bool AiService::startModelList(AiProviderId id) {
  if (!prepare(Job::kModels, id)) return false;
  cancel_ = false;
  startedAt_ = millis();
  state_ = State::kConnecting;
  xTaskNotifyGive(task_);
  return true;
}

void AiService::cancel() {
  if (busy()) cancel_ = true;
}

void AiService::acknowledge() {
  if (!busy()) {
    state_ = State::kIdle;
    job_ = Job::kNone;
    conversation_ = nullptr;
    wav_ = nullptr;
  }
}

size_t AiService::takeText(PString& into) {
  if (textLock_ == nullptr) return 0;
  xSemaphoreTake(textLock_, portMAX_DELAY);
  const size_t added = incoming_.size();
  if (added > 0) {
    into += incoming_;
    incoming_.clear();
  }
  xSemaphoreGive(textLock_);
  return added;
}

void AiService::finish(State state) {
  http_.close();
  if (cancel_.load() && state != State::kDone) {
    reply_.error.assign("Cancelado.");
    state = State::kCancelled;
  }
  state_ = state;
}

void AiService::taskEntry(void* self) {
  static_cast<AiService*>(self)->run();
}

void AiService::run() {
  while (true) {
    ulTaskNotifyTake(pdTRUE, portMAX_DELAY);
    switch (job_) {
      case Job::kChat:
        runChat();
        break;
      case Job::kTranscribe:
        runTranscription();
        break;
      case Job::kModels:
        runModels();
        break;
      case Job::kNone:
        break;
    }
  }
}

void AiService::runChat() {
  AiProvider& p = provider(settings_.provider);
  char key[AiConfig::kKeyMax + 1];
  if (!config_->readKey(settings_.provider, key, sizeof(key))) {
    reply_.error.assign("Não foi possível ler a chave da NVS.");
    finish(State::kFailed);
    return;
  }

  const AiProvider::DeltaFn delta = [this](const char* text, size_t length) {
    xSemaphoreTake(textLock_, portMAX_DELAY);
    incoming_.append(text, length);
    xSemaphoreGive(textLock_);
    if (firstTokenAt_.load() == 0) firstTokenAt_ = millis();
    state_ = State::kStreaming;
  };

  const size_t dropped = fitHistory(p);

  State result = State::kFailed;
  for (uint8_t attempt = 0; attempt < 2; ++attempt) {
    HttpHeader headers[AiProvider::kMaxHeaders];
    const size_t count = p.chatHeaders(headers, key, settings_);
    state_ = State::kConnecting;
    const bool sent = http_.request(
        "POST", p.host(), p.chatPath(settings_), headers, count,
        [&](BodySink& sink) { p.writeChat(sink, *conversation_, settings_); }, kChatIdleTimeoutMs);
    wipe(headers, count);
    if (!sent) {
      reply_.error.assign("Falha de rede: ");
      reply_.error += http_.error().c_str();
      break;
    }
    if (http_.status() != 200) {
      const String body = http_.readAll(4096);
      const bool retry = p.describeError(http_.status(), body, settings_, reply_);
      http_.close();
      if (retry && attempt == 0) {
        Serial.println("IA: repetindo sem blocos de raciocínio nem recursos beta");
        settings_.compat = true;
        reply_.clear();
        continue;
      }
      break;
    }

    state_ = State::kWaiting;
    p.beginStream(settings_);
    String line;
    String event;
    String data;
    bool fatal = false;
    while (http_.readLine(line)) {
      if (line.length() == 0) {
        if (data.length() > 0 || event.length() > 0) {
          if (!p.onEvent(event, data, reply_, delta)) {
            fatal = true;
            break;
          }
        }
        event = "";
        data = "";
        continue;
      }
      if (line[0] == ':') continue;  // comment / keep-alive
      if (line.startsWith("event:")) {
        event = line.substring(6);
        event.trim();
      } else if (line.startsWith("data:")) {
        if (data.length() > 0) data += '\n';
        data += line.c_str() + (line.length() > 5 && line[5] == ' ' ? 6 : 5);
      }
    }
    if (!fatal && data.length() > 0) fatal = !p.onEvent(event, data, reply_, delta);
    p.endStream(reply_);
    if (!fatal && http_.error().length() > 0 && !cancel_.load()) {
      reply_.error.assign("Conexão interrompida: ");
      reply_.error += http_.error().c_str();
    }
    result = reply_.error.empty() ? State::kDone : State::kFailed;
    break;
  }
  memset(key, 0, sizeof(key));
  if (dropped > 0 && result == State::kDone) {
    char note[96];
    snprintf(note, sizeof(note), "%u mensagens antigas ficaram fora do envio (limite de tamanho).",
             static_cast<unsigned>(dropped));
    if (!reply_.notice.empty()) reply_.notice += " ";
    reply_.notice += note;
  }
  finish(result);
}

// Leaves the oldest messages out, always from the front and up to a user
// message (so replayed Claude blocks stay valid and the history still starts
// with the user), until the request fits kMaxRequestBytes.  Returns how many
// messages were left out.
size_t AiService::fitHistory(AiProvider& p) {
  const PVector<ChatMessage>& messages = conversation_->messages;
  for (;;) {
    CountingSink counter;
    p.writeChat(counter, *conversation_, settings_);
    if (counter.total <= kMaxRequestBytes) break;
    size_t next = settings_.firstMessage + 1;
    while (next < messages.size() && messages[next].role != ChatRole::kUser) ++next;
    if (next >= messages.size()) break;  // only the newest turn is left
    settings_.firstMessage = next;
  }
  if (settings_.firstMessage > 0) {
    Serial.printf("IA: %u mensagens antigas fora do envio\n",
                  static_cast<unsigned>(settings_.firstMessage));
  }
  return settings_.firstMessage;
}

void AiService::runTranscription() {
  char key[AiConfig::kKeyMax + 1];
  if (!config_->readKey(AiProviderId::kGemini, key, sizeof(key))) {
    reply_.error.assign("Não foi possível ler a chave da NVS.");
    finish(State::kFailed);
    return;
  }
  State result = State::kFailed;
  const char* models[] = {GeminiProvider::kTranscriptionModel, config_->model(AiProviderId::kGemini)};
  for (const char* model : models) {
    HttpHeader headers[AiProvider::kMaxHeaders];
    size_t count = gemini_.authHeaders(headers, key);
    headers[count++] = {"content-type", "application/json"};
    settings_.model.assign(model);
    const bool sent = http_.request(
        "POST", gemini_.host(), gemini_.transcriptionPath(model), headers, count,
        [&](BodySink& sink) { gemini_.writeTranscription(sink, wav_, wavLength_); },
        kShortIdleTimeoutMs);
    wipe(headers, count);
    if (!sent) {
      reply_.error.assign("Falha de rede: ");
      reply_.error += http_.error().c_str();
      break;
    }
    if (http_.status() == 404 && model == models[0]) {
      http_.close();
      continue;  // transcription model unavailable for this key: use the chat model
    }
    if (http_.status() != 200) {
      gemini_.describeError(http_.status(), http_.readAll(4096), settings_, reply_);
      break;
    }
    state_ = State::kStreaming;
    gemini_.parseTranscription(http_.body(), reply_.text, reply_.error);
    result = reply_.error.empty() ? State::kDone : State::kFailed;
    break;
  }
  memset(key, 0, sizeof(key));
  finish(result);
}

void AiService::runModels() {
  AiProvider& p = provider(settings_.provider);
  char key[AiConfig::kKeyMax + 1];
  if (!config_->readKey(settings_.provider, key, sizeof(key))) {
    reply_.error.assign("Não foi possível ler a chave da NVS.");
    finish(State::kFailed);
    return;
  }
  State result = State::kDone;
  String token;
  for (uint8_t page = 0; page < 5; ++page) {
    HttpHeader headers[AiProvider::kMaxHeaders];
    const size_t count = p.authHeaders(headers, key);
    const bool sent = http_.request("GET", p.host(), p.modelsPath(token), headers, count, nullptr,
                                    kShortIdleTimeoutMs);
    wipe(headers, count);
    if (!sent) {
      reply_.error.assign("Falha de rede: ");
      reply_.error += http_.error().c_str();
      result = State::kFailed;
      break;
    }
    if (http_.status() != 200) {
      p.describeError(http_.status(), http_.readAll(4096), settings_, reply_);
      result = State::kFailed;
      break;
    }
    state_ = State::kStreaming;
    token = p.parseModels(http_.body(), models_);
    http_.close();
    if (token.length() == 0) break;
  }
  memset(key, 0, sizeof(key));
  finish(result);
}
