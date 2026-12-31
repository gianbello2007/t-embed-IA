#include "apps/TalkApp.h"

#include <time.h>

#include "agent/Signals.h"
#include "agent/ToolSpecs.h"
#include "agent/Toolbox.h"
#include "ai/AiConfig.h"
#include "ai/AiProvider.h"
#include "ai/AiService.h"
#include "core/AppManager.h"
#include "hardware/Microphone.h"
#include "hardware/Rgb.h"
#include "hardware/Speaker.h"
#include "services/Settings.h"
#include "services/TimeService.h"

namespace {
// Speech queued before it starts to play, so a slow packet is not heard.
constexpr size_t kPrebuffer = voice::kSpeechRate * 2 * 3 / 10;  // 300 ms
constexpr uint32_t kEchoMs = 200;            // let the room go quiet before listening
constexpr uint32_t kAnswerTimeoutMs = 9000;  // nothing came back: listen again
constexpr uint32_t kResultTimeoutMs = 30000;  // the same after a function: there may be a picture to look at
constexpr uint32_t kSilenceMs = 90000;       // an open microphone costs quota
constexpr int kVolumeStep = 5;

const char kPrompt[] =
    "Você está num bate-papo por voz no T-Embed AI, um aparelho de bolso com microfone e alto-falante pequenos. "
    "Fale português do Brasil, a não ser que a pessoa fale ou peça outro idioma. Converse de um jeito natural, "
    "simpático e descontraído, como quem fala com um amigo. Responda em uma a três frases curtas; só se estenda "
    "quando pedirem detalhes, uma história ou uma explicação. Tudo o que você diz é ouvido, não lido: nada de "
    "listas, títulos, símbolos, código ou endereços. Faça perguntas de volta quando ajudar a conversa, sem exagero. "
    "Se não entender o áudio, peça para repetir em vez de adivinhar. Se não souber algo, diga que não sabe.";

const char kActingPrompt[] =
    " Enquanto uma ferramenta funciona você fica em silêncio; antes de uma que demora ou que pede a confirmação da "
    "pessoa, avise em poucas palavras o que vai fazer. Depois conte o resultado falando, sem ler listas inteiras.";

uint32_t nowSeconds() {
  const time_t now = time(nullptr);
  return now > 1700000000 ? static_cast<uint32_t>(now) : 0;
}

void trim(PString& text) {
  while (!text.empty() && (text.back() == ' ' || text.back() == '\n')) text.pop_back();
  size_t from = 0;
  while (from < text.size() && (text[from] == ' ' || text[from] == '\n')) ++from;
  text.erase(0, from);
}
}  // namespace

void TalkApp::begin(AiConfig& config, AiService& ai, ConversationStore& store, Microphone& mic, Speaker& speaker) {
  config_ = &config;
  ai_ = &ai;
  store_ = &store;
  mic_ = &mic;
  speaker_ = &speaker;
}

void TalkApp::onEnter() {
  stage_ = Stage::kIntro;
  conversation_.clear();
  saved_ = false;
  heard_.clear();
  said_.clear();
  mascot_.play(Mascot::Mood::kHappy);
}

void TalkApp::onExit() {
  if (stage_ == Stage::kTalking) {
    commit();
    if (turn_ == Turn::kActing) save();
    hangUp();
  }
  restart_ = false;
  stage_ = Stage::kIntro;
  if (prefsDirty_) config_->save();
  prefsDirty_ = false;
}

// Stops the sound at once; the connection closes in the background.
void TalkApp::hangUp() {
  if (turn_ == Turn::kActing) services_->toolbox->cancel();
  turn_ = Turn::kConnecting;
  mic_->stopStream();
  speaker_->stop();
  services_->rgb->setActivity(false, 0);
  if (ai_->busy()) ai_->cancel();
  closing_ = true;
}

void TalkApp::service() {
  if (stage_ == Stage::kTalking && turn_ == Turn::kActing) serviceActing();
  if (!closing_ || !ai_->finished()) return;
  closing_ = false;
  ai_->acknowledge();
  ai_->releaseAudio();
  if (restart_) {
    restart_ = false;
    start();
  }
}

PString TalkApp::systemPrompt() const {
  PString prompt(kPrompt);
  if (config_->prefs().actions) {  // the context has the name and the time
    prompt += agent::kAgentPrompt;
    prompt += kActingPrompt;
    prompt += '\n';
    prompt += services_->toolbox->context(true);
    return prompt;
  }
  const char* name = services_->settings->data().userName;
  if (name[0] != '\0') {
    prompt += " A pessoa se chama ";
    prompt += name;
    prompt += '.';
  }
  if (services_->clock->valid()) {
    static const char* const kDays[] = {"domingo", "segunda-feira", "terça-feira", "quarta-feira",
                                        "quinta-feira", "sexta-feira", "sábado"};
    const time_t now = time(nullptr);
    struct tm local;
    localtime_r(&now, &local);
    char line[96];
    snprintf(line, sizeof(line), " A conversa começou às %02d:%02d de %s, %02d/%02d/%d.", local.tm_hour, local.tm_min,
             kDays[local.tm_wday], local.tm_mday, local.tm_mon + 1, local.tm_year + 1900);
    prompt += line;
  }
  return prompt;
}

// Continues the conversation on screen, or begins a new one.
void TalkApp::start() {
  if (closing_) {
    restart_ = true;
    return;
  }
  if (ai_->busy()) {
    services_->apps->toast("A IA ainda está respondendo", theme::kWarning);
    return;
  }
  if (services_->toolbox->busy()) {
    services_->apps->toast("A IA ainda está agindo no Chat", theme::kWarning);
    return;
  }
  if (!ai_->startTalk(systemPrompt(), !conversation_.messages.empty(), config_->prefs().actions)) {
    const PString error = ai_->reply().error;
    ai_->acknowledge();
    finish("Não deu certo", error.c_str(), false);
    return;
  }
  heard_.clear();
  said_.clear();
  for (float& bar : bars_) bar = 0;
  interruptions_ = turns_ = 0;
  acted_ = false;
  speaker_->setVolume(config_->prefs().volume);
  stage_ = Stage::kTalking;
  turn_ = Turn::kConnecting;
  turnAt_ = activeAt_ = millis();
  services_->rgb->setActivity(true, theme::kLedInfo);
  invalidate();
}

void TalkApp::finish(const char* title, const char* message, bool good) {
  snprintf(title_, sizeof(title_), "%s", title);
  message_.assign(message);
  good_ = good;
  stage_ = Stage::kEnded;
  mascot_.play(good ? Mascot::Mood::kHappy : Mascot::Mood::kError);
  invalidate();
}

void TalkApp::listen() {
  speaker_->stop();
  if (services_->toolbox->opening()) {  // Gemini was asked to open an app
    commit();
    hangUp();
    finish("Até já!", "Clique para continuar a conversa.", true);
    services_->toolbox->turnEnded();
    return;
  }
  if (!mic_->startStream()) {
    hangUp();
    finish("Não deu certo", mic_->error(), false);
    return;
  }
  turn_ = Turn::kListening;
  turnAt_ = activeAt_ = millis();
  captionStart_ = 0;
  services_->rgb->setActivity(true, theme::kLedListening);
}

bool TalkApp::answerReady() const {
  if (services_->signals->sounding()) return false;  // a melody that it was asked for
  const size_t queued = ai_->speech().available();
  return queued >= kPrebuffer || (queued > 0 && !ai_->live().answering());
}

void TalkApp::speak() {
  mic_->stopStream();
  ai_->live().endUtterance();  // the microphone pauses
  speechFrom_ = ai_->speech().consumed();
  if (!speaker_->playStream(ai_->speech(), voice::kSpeechRate)) {
    hangUp();
    finish("Não deu certo", speaker_->error(), false);
    return;
  }
  interruptions_ = ai_->live().interruptions();
  turn_ = Turn::kSpeaking;
  turnAt_ = millis();
  captionStart_ = 0;
  services_->rgb->setActivity(true, theme::kLedAccent);
}

void TalkApp::interrupt() {
  ai_->live().skipAnswer();
  commit();
  listen();
}

void TalkApp::commit(const PVector<voice::LiveCall>* calls) {
  trim(heard_);
  trim(said_);
  if (heard_.empty() && said_.empty() && calls == nullptr) return;
  if (conversation_.messages.empty()) {
    conversation_.created = nowSeconds();
    conversation_.title = "Bate-papo";
    if (!heard_.empty()) {
      conversation_.title += ": ";
      size_t cut = min<size_t>(heard_.size(), 36);
      while (cut > 0 && cut < heard_.size() && (static_cast<uint8_t>(heard_[cut]) & 0xC0) == 0x80) --cut;
      conversation_.title.append(heard_, 0, cut);
      if (cut < heard_.size()) conversation_.title += "…";
    }
  }
  if (!acted_ || !heard_.empty()) {
    ChatMessage person;
    person.role = ChatRole::kUser;
    person.text = heard_.empty() ? PString("(fala sem transcrição)") : heard_;
    person.time = nowSeconds();
    conversation_.messages.push_back(std::move(person));
  }
  acted_ = calls != nullptr;
  if (!said_.empty() || calls != nullptr) {
    ChatMessage answer;
    answer.role = ChatRole::kAssistant;
    answer.text = said_;
    answer.provider.assign(AiConfig::providerSlug(AiProviderId::kGemini));
    answer.model = ai_->jobModel();
    answer.time = nowSeconds();
    if (calls != nullptr) {
      for (const voice::LiveCall& call : *calls) {
        ToolCall c;
        c.id = call.id;
        c.name = call.name;
        c.input = call.input;
        c.label = agent::Toolbox::describe(call.name, call.input);
        answer.calls.push_back(std::move(c));
      }
    }
    conversation_.messages.push_back(std::move(answer));
  }
  heard_.clear();
  said_.clear();
  if (calls == nullptr) save();  // otherwise when they are done
}

void TalkApp::save() {
  if (!store_->available()) return;
  conversation_.updated = nowSeconds();
  if (store_->save(conversation_)) {
    saved_ = true;
  } else {
    services_->apps->toast("Falha ao salvar no MicroSD", theme::kError);
  }
}

// ------------------------------------------------------------- functions

// Gemini stops until it has the results, and so does the microphone.
void TalkApp::act() {
  PVector<voice::LiveCall> calls;
  if (!ai_->live().takeCalls(calls, ticket_)) return;
  mic_->stopStream();
  ai_->live().endUtterance();
  commit(&calls);
  turn_ = Turn::kActing;
  turnAt_ = millis();
  captionStart_ = 0;
  call_ = 0;
  services_->rgb->setActivity(true, theme::kLedAccent);
  const ToolCall& first = conversation_.messages.back().calls[0];
  services_->toolbox->start(first.name, first.input);
  invalidate();
}

// Also with the confirmation on top of this screen.
void TalkApp::serviceActing() {
  agent::Toolbox& toolbox = *services_->toolbox;
  if (ai_->finished()) {  // the conversation is over: tick() says so
    toolbox.cancel();
    turn_ = Turn::kConnecting;
    save();
    return;
  }
  if (!toolbox.done()) return;
  PVector<ToolCall>& calls = conversation_.messages.back().calls;
  ToolCall& call = calls[call_];
  call.result = toolbox.result();
  call.failed = toolbox.failed();
  call.image = toolbox.image();
  if (!toolbox.label().empty()) call.label = toolbox.label();
  call.done = true;
  invalidate();
  if (++call_ < calls.size()) {
    captionStart_ = 0;
    toolbox.start(calls[call_].name, calls[call_].input);
    return;
  }
  save();
  answerCalls();
}

void TalkApp::answerCalls() {
  voice::LiveSession& live = ai_->live();
  turnAt_ = activeAt_ = millis();
  if (live.callsVoid(ticket_)) {  // another connection: nobody waits for the result
    turn_ = Turn::kConnecting;
    return;
  }
  PVector<voice::LiveResult> results;
  PVector<PString> pictures;
  for (const ToolCall& call : conversation_.messages.back().calls) {
    voice::LiveResult r;
    r.id = call.id;
    r.name = call.name;
    r.text = call.result;
    r.failed = call.failed;
    results.push_back(std::move(r));
    if (call.failed || call.image.path.empty()) continue;
    // The Live API sees pictures as frames of a video.
    PString picture("{\"realtimeInput\":{\"video\":{\"mimeType\":\"");
    picture.reserve(call.image.size / 3 * 4 + 128);
    picture += call.image.mime;
    picture += "\",\"data\":\"";
    PStringSink sink(picture);
    sink.base64File(call.image.path.c_str(), call.image.size);
    picture += "\"}}}";
    pictures.push_back(std::move(picture));
  }
  turns_ = live.turns();
  live.answerCalls(ticket_, results, std::move(pictures));
  turn_ = Turn::kWaiting;
  waitMs_ = kResultTimeoutMs;
  services_->rgb->setActivity(true, theme::kLedInfo);
}

void TalkApp::feedMicrophone() {
  int16_t samples[512];
  for (uint8_t i = 0; i < 10; ++i) {
    const size_t n = mic_->readStream(samples, sizeof(samples) / sizeof(samples[0]));
    if (n == 0) return;
    ai_->live().pushMic(samples, n);
  }
}

void TalkApp::changeVolume(int step) {
  AiPreferences& prefs = config_->prefs();
  prefs.volume = static_cast<uint8_t>(constrain(prefs.volume + step * kVolumeStep, 0, 100));
  speaker_->setVolume(prefs.volume);
  volumeAt_ = millis();
  prefsDirty_ = true;
  invalidate();
}

bool TalkApp::handle(const InputEvent& event) {
  const bool press = event.type == InputEventType::kPrimaryClick;
  const int step = event.type == InputEventType::kRotateClockwise          ? 1
                   : event.type == InputEventType::kRotateCounterClockwise ? -1
                                                                           : 0;
  if (stage_ != Stage::kTalking) {
    if (press) {
      start();
      return true;
    }
    if (step != 0 && stage_ == Stage::kIntro) {
      config_->nextVoice(step);
      prefsDirty_ = true;
      invalidate();
      return true;
    }
    return step != 0;  // the user button closes the app
  }
  if (step != 0) {
    changeVolume(step);
    return true;
  }
  if (press) {
    if (turn_ == Turn::kSpeaking) {
      interrupt();
    } else if (turn_ == Turn::kListening) {
      feedMicrophone();
      mic_->stopStream();
      ai_->live().endUtterance();
      turn_ = Turn::kWaiting;
      turnAt_ = millis();
      waitMs_ = kAnswerTimeoutMs;
      turns_ = ai_->live().turns();
      services_->rgb->setActivity(true, theme::kLedInfo);
    }
    invalidate();
    return true;
  }
  if (event.type == InputEventType::kBackClick) {
    if (turn_ == Turn::kActing) {
      services_->toolbox->cancel();  // Gemini is told, and the conversation goes on
      return true;
    }
    commit();
    hangUp();
    finish("Até já!", saved_ ? "A conversa ficou guardada no Chat." : "Quando quiser, é só chamar.", true);
    return true;
  }
  return false;
}

void TalkApp::tick() {
  if (stage_ != Stage::kTalking) return;
  voice::LiveSession& live = ai_->live();
  const uint32_t now = millis();
  if (live.take(heard_, said_)) activeAt_ = now;

  if (turn_ == Turn::kSpeaking) {
    speaker_->tick();
    activeAt_ = now;
    if (live.interruptions() != interruptions_) {
      commit();
      listen();
      return;
    }
    if (!live.answering() && ai_->speech().available() == 0) speaker_->finishStream();
    if (!speaker_->playing()) {
      live.take(heard_, said_);
      if (!live.callsWaiting()) commit();  // otherwise act() does it
      turn_ = Turn::kConnecting;  // listens again once the room is quiet
      turnAt_ = now;
    }
  } else if (turn_ == Turn::kActing) {
    activeAt_ = now;
  } else if (ai_->finished()) {
    // The server or the network ended it.
    const PString error = ai_->reply().error;
    commit();
    hangUp();
    finish("A conversa caiu", error.c_str(), false);
    return;
  } else {
    if (live.interruptions() != interruptions_) {
      interruptions_ = live.interruptions();
      said_.clear();  // an answer that was never heard
    }
    if (turn_ != Turn::kConnecting && !live.ready()) {
      mic_->stopStream();
      turn_ = Turn::kConnecting;
      turnAt_ = now;
    }
    if (turn_ == Turn::kListening) feedMicrophone();
    if (answerReady()) {
      speak();
      return;
    }
    if (live.callsWaiting()) {  // once everything said before them was heard
      if (ai_->speech().available() == 0) act();
      return;
    }
    // listen() sets the clocks after `now` was read, so nothing below may
    // compare them in this pass: the difference would wrap around.
    if (turn_ == Turn::kConnecting && live.ready() && now - turnAt_ >= kEchoMs) {
      listen();
      return;
    }
    if (turn_ == Turn::kWaiting && !live.answering() && !services_->signals->sounding() &&
        (now - turnAt_ > waitMs_ || live.turns() != turns_)) {
      listen();
      return;
    }
    if (turn_ == Turn::kListening && now - activeAt_ > kSilenceMs) {
      commit();
      hangUp();
      finish("Pausei a conversa", "Ninguém falou por um minuto e meio.", true);
      return;
    }
  }

  if (now - barsAt_ >= 50) {
    barsAt_ = now;
    for (uint8_t i = kBars - 1; i > 0; --i) bars_[i] = bars_[i - 1];
    bars_[0] = turn_ == Turn::kSpeaking ? speaker_->level() : turn_ == Turn::kListening ? mic_->level() : 0.0f;
  }
}

bool TalkApp::animating() const {
  return stage_ == Stage::kTalking || mascot_.animating();
}

// ------------------------------------------------------------------ drawing

void TalkApp::drawIntro(Gfx& gfx) {
  constexpr int16_t cx = theme::kWidth / 2;
  const int16_t top = theme::kContentTop;
  if (mascot_.mood() == Mascot::Mood::kHappy && !mascot_.animating()) mascot_.play(Mascot::Mood::kIdle);
  mascot_.draw(gfx, cx, top + 44, 3);
  gfx.text("Vamos conversar?", cx, top + 48, Font::kTitle, theme::kText, TC_DATUM);
  if (!config_->hasKey(AiProviderId::kGemini)) {
    gfx.textBlock("Configure a chave do Google em Configurações → IA.", cx, top + 78, theme::kWidth - 40, Font::kSmall,
                  theme::kWarning, 2, TC_DATUM);
    gfx.hint("botão: voltar");
    return;
  }
  gfx.text(config_->prefs().actions ? "Converse, ou peça para eu fazer algo."
                                    : "Eu ouço, respondo em voz alta e passo a vez.", cx, top + 76, Font::kSmall, theme::kTextMuted, TC_DATUM);
  char voice[48];
  snprintf(voice, sizeof(voice), "Voz %s · %s", config_->voice().id, config_->voice().label);
  const int16_t half = gfx.textWidth(voice, Font::kSmall) / 2 + 22;
  gfx.badge(voice, cx, top + 98, theme::kSurface, theme::kText, TC_DATUM);
  gfx.icon(Icon::kChevronLeft, cx - half, top + 107, 14, theme::kAccent);
  gfx.icon(Icon::kChevronRight, cx + half, top + 107, 14, theme::kAccent);
  gfx.hint("gire: voz · clique: começar · botão: voltar");
}

// The sound spreads from the mascot to both sides.
void TalkApp::drawBars(Gfx& gfx, int16_t cx, int16_t middle, uint16_t color) {
  Canvas& c = gfx.canvas();
  for (uint8_t i = 0; i < kBars; ++i) {
    const int16_t h = 3 + static_cast<int16_t>(30 * min(1.0f, bars_[i]) * (1.0f - 0.45f * i / kBars));
    const uint8_t alpha = static_cast<uint8_t>(235 - 190 * i / kBars);
    const uint16_t shade = Canvas::alphaBlend(alpha, color, theme::kBackground);
    const int16_t x = 42 + i * 7;
    c.fillSmoothRoundRect(cx + x, middle - h / 2, 3, h, 1, shade);
    c.fillSmoothRoundRect(cx - x - 3, middle - h / 2, 3, h, 1, shade);
  }
}

// How much of the answer has been heard: the text arrives before the sound.
size_t TalkApp::spokenChars() const {
  const size_t played = ai_->speech().consumed() - speechFrom_;
  const size_t received = ai_->speech().written() - speechFrom_;
  if (received == 0 || (played >= received && !ai_->live().answering())) return said_.size();
  const size_t shown = static_cast<size_t>(static_cast<uint64_t>(said_.size()) * played / received) + 20;
  if (shown >= said_.size()) return said_.size();
  const size_t space = said_.find(' ', shown);
  return space == PString::npos ? said_.size() : space;
}

// The last three lines of text[0..visible).
void TalkApp::drawCaption(Gfx& gfx, const PString& text, size_t visible, int16_t y, uint16_t color) {
  constexpr uint8_t kLines = 3;
  constexpr int16_t kLineHeight = 19;
  constexpr int16_t kWidth = theme::kWidth - 36;
  if (captionStart_ > visible) captionStart_ = 0;
  char lines[kLines][120];
  while (true) {
    const PString part(text, captionStart_, visible - captionStart_);
    size_t used = 0;
    size_t first = 0;
    uint8_t count = 0;
    while (used < part.size() && count < kLines) {
      const size_t step = gfx.wrapLine(part.c_str() + used, Font::kBody, kWidth, lines[count], sizeof(lines[count]));
      if (step == 0) break;
      if (count == 0) first = step;
      used += step;
      ++count;
    }
    if (used < part.size() && first > 0) {
      captionStart_ += first;  // scrolls up one line
      continue;
    }
    for (uint8_t i = 0; i < count; ++i) {
      gfx.text(lines[i], theme::kWidth / 2, y + i * kLineHeight, Font::kBody, color, TC_DATUM);
    }
    return;
  }
}

void TalkApp::drawTalking(Gfx& gfx) {
  constexpr int16_t cx = theme::kWidth / 2;
  const int16_t top = theme::kContentTop;
  const char* status = "Conectando…";
  const char* hint = "botão: encerrar";
  uint16_t color = theme::kTextFaint;
  Mascot::Mood mood = Mascot::Mood::kWalking;
  switch (turn_) {
    case Turn::kConnecting:
      if (!conversation_.messages.empty() && millis() - turnAt_ < 1200) {
        status = "Sua vez…";
        mood = Mascot::Mood::kListening;
      }
      break;
    case Turn::kListening:
      status = heard_.empty() ? "Pode falar" : "Ouvindo…";
      hint = "clique: já falei · gire: volume · botão: fim";
      color = theme::kAccent;
      mood = Mascot::Mood::kListening;
      break;
    case Turn::kWaiting:
      status = "Pensando…";
      mood = Mascot::Mood::kThinking;
      break;
    case Turn::kSpeaking:
      status = "Respondendo";
      hint = "clique: interromper · gire: volume · botão: fim";
      color = theme::kInfo;
      mood = Mascot::Mood::kListening;  // the arms follow the voice
      break;
    case Turn::kActing:
      status = services_->toolbox->hint()[0] != '\0' ? services_->toolbox->hint() : "Agindo…";
      hint = "botão: cancelar";
      color = theme::kAccent;
      mood = Mascot::Mood::kThinking;
      break;
  }
  drawBars(gfx, cx, top + 28, color);
  mascot_.setMood(mood);
  mascot_.setLevel(bars_[0]);
  mascot_.draw(gfx, cx, top + 44, 3);
  if (volumeAt_ != 0 && millis() - volumeAt_ < 1500) {
    char volume[24];
    snprintf(volume, sizeof(volume), "Volume %u%%", config_->prefs().volume);
    gfx.text(volume, cx, top + 50, Font::kSmall, theme::kText, TC_DATUM);
  } else {
    gfx.textFit(status, cx, top + 50, theme::kWidth - 24, Font::kSmall, theme::kTextMuted, TC_DATUM);
  }
  if (turn_ == Turn::kActing) {
    const PVector<ToolCall>& calls = conversation_.messages.back().calls;
    const PString& label = calls[min(call_, calls.size() - 1)].label;
    drawCaption(gfx, label, label.size(), top + 69, theme::kText);
  } else if (turn_ == Turn::kSpeaking) {
    drawCaption(gfx, said_, spokenChars(), top + 69, theme::kText);
  } else {
    drawCaption(gfx, heard_, heard_.size(), top + 69, theme::kTextMuted);
  }
  gfx.hint(hint);
}

void TalkApp::draw(Gfx& gfx) {
  gfx.canvas().fillRect(0, theme::kContentTop, theme::kWidth, theme::kContentHeight, theme::kBackground);
  switch (stage_) {
    case Stage::kIntro:
      drawIntro(gfx);
      break;
    case Stage::kTalking:
      drawTalking(gfx);
      break;
    case Stage::kEnded:
      mascot_.scene(gfx, title_, message_.c_str());
      gfx.hint(conversation_.messages.empty() ? "clique: tentar de novo · botão: voltar"
                                              : "clique: continuar · botão: voltar");
      break;
  }
}
