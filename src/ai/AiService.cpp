#include "ai/AiService.h"

#include <esp_random.h>

#include "agent/ToolSpecs.h"
#include "ai/AiConfig.h"
#include "core/Psram.h"
#include "hardware/SpiBus.h"
#include "services/WiFiService.h"

extern const uint8_t kRootCaBundle[] asm("_binary_data_cert_x509_crt_bundle_bin_start");

namespace {
constexpr uint32_t kChatIdleTimeoutMs = 120000;   // long thinking pauses
constexpr uint32_t kShortIdleTimeoutMs = 45000;   // model lists, transcription
constexpr uint32_t kTaskStack = 16384;
// One line of a stream: the results of a web search and the arguments of a
// function (a whole file, from Gemini) come in a single one.
constexpr size_t kMaxStreamLine = 1024 * 1024;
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

const char kSystemSearch[] =
    "Pesquise na web e responda à consulta em português, só com o que encontrou: fatos, números e datas, em até 200 "
    "palavras, sem introdução. Diga de quando é a informação. Se não encontrar, diga isso.";

// Sound buffers (powers of two): 43 s of speech, less when memory is short,
// and 4 s of microphone for when the network stalls.
constexpr size_t kSpeechBytes = 2UL * 1024UL * 1024UL;
constexpr size_t kMinSpeechBytes = 128UL * 1024UL;
constexpr size_t kMicBytes = 128UL * 1024UL;
constexpr uint8_t kMaxReconnects = 3;  // in a row, without a word in between

// The voice protocol over the shared HTTPS connection.
class HttpTransport : public voice::LiveTransport {
 public:
  explicit HttpTransport(HttpsClient& http) : http_(http) {}
  int read(uint8_t* buffer, size_t size, uint32_t waitMs) override {
    const uint32_t start = millis();
    while (true) {
      const int n = http_.rawRead(buffer, size);
      if (n != 0 || millis() - start >= waitMs) return n;
      vTaskDelay(pdMS_TO_TICKS(5));
    }
  }
  bool write(const uint8_t* data, size_t length) override { return http_.rawWrite(data, length); }
  uint32_t now() override { return millis(); }
  void sleep(uint32_t ms) override { vTaskDelay(pdMS_TO_TICKS(ms)); }
  uint32_t random() override { return esp_random(); }

 private:
  HttpsClient& http_;
};

// Finds the sound (and an error) in a streamed Gemini reply.
class SpeechReader : public voice::JsonStream::Handler {
 public:
  SpeechReader(voice::SpeechSink& sink, const voice::SpeechSink::Wait& wait, PString& error)
      : sink_(sink), wait_(wait), error_(error) {}
  void onString(const char* path, const char* text, size_t length, bool last) override {
    if (strcmp(path, "candidates.content.parts.inlineData.data") == 0) {
      sink_.feed(text, length, last, wait_);
    } else if (strcmp(path, "error.message") == 0) {
      error_.append(text, length);
    }
  }
  void onLiteral(const char*, const char*) override {}
  void onObject(const char*) override {}

 private:
  voice::SpeechSink& sink_;
  const voice::SpeechSink::Wait& wait_;
  PString& error_;
};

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
    settings_.tools = prefs.actions;
    settings_.webSearch = prefs.actions && prefs.webSearch;
    if (settings_.tools) settings_.system += agent::kAgentPrompt;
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

bool AiService::startSearch(const PString& query) {
  if (!prepare(Job::kSearch, AiProviderId::kGemini)) return false;
  settings_.system.assign(kSystemSearch);
  settings_.webSearch = true;
  searchChat_.clear();
  ChatMessage question;
  question.text = query;
  searchChat_.messages.push_back(std::move(question));
  conversation_ = &searchChat_;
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

bool AiService::reserveAudio(bool microphone) {
  if (speech_.memory() == nullptr) {
    size_t size = kSpeechBytes;
    void* memory = nullptr;
    while (memory == nullptr && size >= kMinSpeechBytes) {
      memory = heap_caps_malloc(size, MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
      if (memory == nullptr) size /= 2;
    }
    speech_.attach(static_cast<uint8_t*>(memory), memory != nullptr ? size : 0);
  }
  if (microphone && micMemory_ == nullptr) {
    micMemory_ = static_cast<uint8_t*>(heap_caps_malloc(kMicBytes, MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT));
  }
  if (speech_.memory() == nullptr || (microphone && micMemory_ == nullptr)) {
    reply_.error.assign("Sem memória para o som.");
    releaseAudio();
    state_ = State::kFailed;
    return false;
  }
  speech_.reset();
  return true;
}

void AiService::releaseAudio() {
  if (busy()) return;
  if (speech_.memory() != nullptr) heap_caps_free(speech_.memory());
  if (micMemory_ != nullptr) heap_caps_free(micMemory_);
  speech_.attach(nullptr, 0);
  micMemory_ = nullptr;
}

bool AiService::startTalk(const PString& system, bool resume, bool tools) {
  if (!prepare(Job::kTalk, AiProviderId::kGemini)) {
    if (!config_->hasKey(AiProviderId::kGemini) && wifi_->connected()) {
      reply_.error.assign("O bate-papo usa a voz do Gemini: configure a chave do Google em Configurações → IA.");
    }
    return false;
  }
  if (!reserveAudio(true)) return false;
  settings_.system = system;
  settings_.tools = tools;
  settings_.webSearch = tools && config_->prefs().webSearch;
  live_.begin(micMemory_, kMicBytes, resume);
  cancel_ = false;
  startedAt_ = millis();
  state_ = State::kConnecting;
  xTaskNotifyGive(task_);
  return true;
}

bool AiService::startSpeech(const PString& text) {
  if (!prepare(Job::kSpeak, AiProviderId::kGemini)) {
    if (!config_->hasKey(AiProviderId::kGemini) && wifi_->connected()) {
      reply_.error.assign("A leitura em voz alta usa o Gemini: configure a chave do Google.");
    }
    return false;
  }
  if (!reserveAudio(false)) return false;
  speechText_ = text;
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
      case Job::kSearch:
        runChat();
        break;
      case Job::kTranscribe:
        runTranscription();
        break;
      case Job::kModels:
        runModels();
        break;
      case Job::kTalk:
        runTalk();
        break;
      case Job::kSpeak:
        runSpeech();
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
    PString line;
    PString event;
    PString data;
    bool fatal = false;
    while (http_.readLine(line, kMaxStreamLine)) {
      if (line.empty()) {
        if (!data.empty() || !event.empty()) {
          if (!p.onEvent(event, data, reply_, delta)) {
            fatal = true;
            break;
          }
        }
        event.clear();
        data.clear();
        continue;
      }
      if (line[0] == ':') continue;  // comment / keep-alive
      if (line.compare(0, 6, "event:") == 0) {
        event.assign(line, line.size() > 6 && line[6] == ' ' ? 7 : 6, PString::npos);
      } else if (line.compare(0, 5, "data:") == 0) {
        if (!data.empty()) data += '\n';
        data.append(line, line.size() > 5 && line[5] == ' ' ? 6 : 5, PString::npos);
      }
    }
    if (!fatal && !data.empty()) fatal = !p.onEvent(event, data, reply_, delta);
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

void AiService::runTalk() {
  char key[AiConfig::kKeyMax + 1];
  if (!config_->readKey(AiProviderId::kGemini, key, sizeof(key))) {
    reply_.error.assign("Não foi possível ler a chave da NVS.");
    finish(State::kFailed);
    return;
  }
  voice::LiveConfig live;
  live.voice = config_->voice().id;
  live.system = settings_.system;
  uint8_t model = 0;
  uint8_t retries = 0;
  uint32_t turns = 0;
  HttpTransport link(http_);
  while (true) {
    live.tools.clear();
    if (settings_.tools) agent::liveTools(live.tools, settings_.webSearch);
    live.model = GeminiProvider::kLiveModels[model];
    settings_.model.assign(live.model);
    state_ = State::kConnecting;
    HttpHeader headers[AiProvider::kMaxHeaders];
    const size_t count = gemini_.authHeaders(headers, key);
    const bool open = http_.upgrade(gemini_.host(), gemini_.livePath(), headers, count, kShortIdleTimeoutMs);
    wipe(headers, count);
    if (!open && http_.status() != 0) {
      gemini_.describeError(http_.status(), http_.readAll(4096), settings_, reply_);
      break;
    }
    voice::LiveSession::End end = voice::LiveSession::End::kLost;
    const bool resuming = live_.canResume();
    if (open) {
      state_ = State::kStreaming;
      end = live_.run(link, live, cancel_);
      http_.close();
    }
    if (end == voice::LiveSession::End::kCancelled || cancel_.load()) break;
    if (live_.turns() != turns) {
      turns = live_.turns();
      retries = 0;
    }
    if (open && live_.modelMissing() && model + 1 < GeminiProvider::kLiveModelCount) {
      ++model;
      continue;
    }
    if (open && !live_.everReady() && resuming) {
      live_.forget();  // too old to continue: start afresh
      continue;
    }
    // The search needs a paid plan and a model may refuse the functions: the
    // conversation matters more, so it goes on without them.
    if (open && live_.refused() && (settings_.webSearch || (settings_.tools && !live_.everReady())) &&
        (!live_.everReady() || live_.canResume())) {
      if (settings_.webSearch) {
        settings_.webSearch = false;
      } else {
        settings_.tools = false;
      }
      Serial.println(settings_.tools ? "Bate-papo: sem a pesquisa" : "Bate-papo: sem as funções");
      continue;
    }
    // A connection lasts about 10 minutes; the conversation goes on in the
    // next one.  Also after the Wi-Fi drops for a moment.
    const bool worthRetrying = end == voice::LiveSession::End::kReconnect || live_.canResume();
    if (worthRetrying && retries < kMaxReconnects) {
      ++retries;
      Serial.printf("Bate-papo: reconectando (%u)\n", retries);
      vTaskDelay(pdMS_TO_TICKS(2000UL * (retries - 1)));
      continue;
    }
    if (open) {
      live_.describe(reply_.error);
    } else {
      reply_.error.assign("Falha de rede: ");
      reply_.error += http_.error().c_str();
    }
    break;
  }
  memset(key, 0, sizeof(key));
  finish(State::kFailed);
}

void AiService::runSpeech() {
  char key[AiConfig::kKeyMax + 1];
  if (!config_->readKey(AiProviderId::kGemini, key, sizeof(key))) {
    reply_.error.assign("Não foi possível ler a chave da NVS.");
    finish(State::kFailed);
    return;
  }
  voice::SpeechSink sink(speech_);
  const voice::SpeechSink::Wait wait = [this]() {
    vTaskDelay(pdMS_TO_TICKS(10));
    return !cancel_.load();
  };
  State result = State::kFailed;
  for (uint8_t i = 0; i < GeminiProvider::kSpeechModelCount && !cancel_.load(); ++i) {
    const char* model = GeminiProvider::kSpeechModels[i];
    settings_.model.assign(model);
    reply_.error.clear();
    state_ = State::kConnecting;
    HttpHeader headers[AiProvider::kMaxHeaders];
    const size_t count = gemini_.chatHeaders(headers, key, settings_);
    const bool sent = http_.request(
        "POST", gemini_.host(), gemini_.speechPath(model), headers, count,
        [&](BodySink& body) { gemini_.writeSpeech(body, speechText_, config_->voice().id); }, kShortIdleTimeoutMs);
    wipe(headers, count);
    if (!sent) {
      reply_.error.assign("Falha de rede: ");
      reply_.error += http_.error().c_str();
      break;
    }
    if (http_.status() != 200) {
      const int status = http_.status();
      gemini_.describeError(status, http_.readAll(4096), settings_, reply_);
      http_.close();
      // No quota left or no such model: the next one has its own.
      if (status == 429 || status == 404 || status >= 500) continue;
      break;
    }
    state_ = State::kStreaming;
    sink.begin();
    PString failure;
    SpeechReader reader(sink, wait, failure);
    voice::JsonStream json(reader);
    uint8_t chunk[512];
    int n;
    while ((n = http_.read(chunk, sizeof(chunk))) > 0) json.feed(reinterpret_cast<const char*>(chunk), n);
    http_.close();
    if (sink.total() > 0) {
      // Cut short, what arrived is still worth hearing.
      result = State::kDone;
      break;
    }
    reply_.error.assign(failure.empty() ? "O Gemini não devolveu áudio." : failure.c_str());
  }
  memset(key, 0, sizeof(key));
  if (result == State::kDone) reply_.error.clear();
  finish(result);
}
