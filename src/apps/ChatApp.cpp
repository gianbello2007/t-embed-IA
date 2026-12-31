#include "apps/ChatApp.h"

#include <time.h>

#include "agent/Toolbox.h"
#include "ai/AiConfig.h"
#include "ai/AiProvider.h"
#include "ai/AiService.h"
#include "core/AppManager.h"
#include "hardware/Microphone.h"
#include "hardware/Rgb.h"
#include "hardware/Speaker.h"
#include "hardware/Storage.h"
#include "services/WiFiService.h"

namespace {
constexpr int16_t kAreaTop = theme::kContentTop;
constexpr int16_t kFooterHeight = 28;
constexpr int16_t kAreaBottom = theme::kHeight - kFooterHeight;
constexpr int16_t kAreaHeight = kAreaBottom - kAreaTop;
constexpr int16_t kSideMargin = 12;
constexpr int16_t kAssistantWidth = theme::kWidth - 2 * kSideMargin;
constexpr int16_t kBubbleMax = 240;
constexpr int16_t kBubblePad = 11;
constexpr int16_t kHeaderHeight = 19;
constexpr int16_t kNoticeLine = 15;
constexpr int16_t kScrollStep = 36;
constexpr int16_t kCallHeight = 18;
constexpr uint8_t kMaxSteps = 15;            // requests of one answer
constexpr uint32_t kContextEveryS = 5 * 60;  // tell the time again after this
constexpr size_t kMaxAttachments = 4;
constexpr uint32_t kMaxBinaryAttachment = 4UL * 1024UL * 1024UL;
constexpr uint32_t kMaxTextAttachment = 64UL * 1024UL;
constexpr size_t kMaxSpokenBytes = 1800;  // about two minutes of speech
constexpr size_t kSpeechPrebuffer = voice::kSpeechRate * 2 * 3 / 10;  // 300 ms

uint32_t nowSeconds() {
  const time_t now = time(nullptr);
  return now > 1700000000 ? static_cast<uint32_t>(now) : 0;
}

void relativeTime(uint32_t stamp, char* out, size_t size) {
  const uint32_t now = nowSeconds();
  out[0] = '\0';
  if (stamp == 0 || now == 0 || now < stamp) return;
  const uint32_t age = now - stamp;
  if (age < 60) {
    snprintf(out, size, "agora");
  } else if (age < 3600) {
    snprintf(out, size, "%lu min", static_cast<unsigned long>(age / 60));
  } else if (age < 86400) {
    snprintf(out, size, "%lu h", static_cast<unsigned long>(age / 3600));
  } else if (age < 7 * 86400) {
    snprintf(out, size, "%lu d", static_cast<unsigned long>(age / 86400));
  } else {
    const time_t t = stamp;
    struct tm local;
    localtime_r(&t, &local);
    strftime(out, size, "%d/%m", &local);
  }
}

void shortCount(uint32_t value, char* out, size_t size) {
  if (value >= 1000) {
    snprintf(out, size, "%.1fk", value / 1000.0f);
  } else {
    snprintf(out, size, "%lu", static_cast<unsigned long>(value));
  }
}

// What the assistant is up to while no text has arrived yet, in the playful
// spirit of Claude Code; one word every few seconds.
const char* thinkingWord(uint32_t elapsedMs) {
  static const char* const kWords[] = {"Pensando", "Matutando", "Ruminando", "Tramando", "Cozinhando ideias",
                                       "Ligando os pontos", "Rabiscando", "Afinando"};
  return kWords[(elapsedMs / 3500) % (sizeof(kWords) / sizeof(kWords[0]))];
}

const char* baseName(const PString& path) {
  const size_t slash = path.find_last_of('/');
  return slash == PString::npos ? path.c_str() : path.c_str() + slash + 1;
}

uint8_t countNoticeLines(Gfx& gfx, const PString& notice) {
  if (notice.empty()) return 0;
  char line[120];
  size_t used = 0;
  uint8_t lines = 0;
  while (used < notice.size() && lines < 3) {
    const size_t step = gfx.wrapLine(notice.c_str() + used, Font::kSmall, kAssistantWidth, line, sizeof(line));
    if (step == 0) break;
    used += step;
    ++lines;
  }
  return max<uint8_t>(1, lines);
}
}  // namespace

void ChatApp::begin(AiConfig& config, AiService& ai, ConversationStore& store, Microphone& mic) {
  config_ = &config;
  ai_ = &ai;
  store_ = &store;
  mic_ = &mic;
  voice_.begin(ai, mic);
}

const char* ChatApp::title() const {
  if (page_ == Page::kList) return "Conversas";
  if (!conversation_.title.empty()) return conversation_.title.c_str();
  return "Nova conversa";
}

bool ChatApp::animating() const {
  if (page_ == Page::kList) return list_.animating();
  if (conversation_.messages.empty() && !streaming_ && mascot_.animating()) return true;
  return streaming_ || reading_ || menu_.animating() || blockSheet_.animating() || fabsf(scroll_ - scrollTarget_) > 0.5f ||
         (menuOpen_ && millis() - menuOpenedAt_ < theme::kSheetMs + 40);
}

void ChatApp::onEnter() {
  actions_.attach(*services_);
  blockSheet_.close();
  if (streaming_) {
    pendingStart_.active = false;
    page_ = Page::kChat;  // a reply kept streaming while we were away
    layoutAll();
    return;
  }
  if (pendingStart_.active) {
    pendingStart_.active = false;
    newConversation();
    pending_.push_back(pendingStart_.attachment);
    compose(pendingStart_.suggestion);
    return;
  }
  showList();
}

void ChatApp::startWithAttachment(const PString& path, uint32_t size, const char* mime,
                                  const char* suggestion) {
  ChatAttachment attachment;
  attachment.path = path;
  attachment.name.assign(baseName(path));
  attachment.mime.assign(mime);
  attachment.size = size;
  pendingStart_.attachment = std::move(attachment);
  pendingStart_.suggestion.assign(suggestion != nullptr ? suggestion : "");
  pendingStart_.active = true;
}

void ChatApp::onResume() {
  if (page_ == Page::kList) refreshList();
  invalidate();
}

void ChatApp::onExit() {
  readNext_ = false;
  if (reading_) stopReading();
}

// ------------------------------------------------------------------ list

void ChatApp::showList() {
  page_ = Page::kList;
  menuOpen_ = false;
  confirmDelete_ = -1;
  refreshList();
}

void ChatApp::refreshList() {
  store_->list(summaries_);
  const uint16_t extra = store_->available() ? 0 : 1;
  list_.reset(static_cast<uint16_t>(1 + summaries_.size() + extra), list_.selected());
  invalidate();
}

bool ChatApp::handleList(const InputEvent& event) {
  if (list_.handle(event)) {
    confirmDelete_ = -1;
    invalidate();
    return true;
  }
  const uint16_t row = list_.selected();
  const bool isSummary = row >= 1 && row - 1 < summaries_.size();
  switch (event.type) {
    case InputEventType::kPrimaryClick:
      if (row == 0) {
        newConversation();
      } else if (isSummary) {
        if (confirmDelete_ == static_cast<int16_t>(row)) {
          store_->remove(summaries_[row - 1].id.c_str());
          confirmDelete_ = -1;
          refreshList();
          services_->apps->toast("Conversa apagada");
        } else {
          openConversation(&summaries_[row - 1]);
        }
      }
      return true;
    case InputEventType::kPrimaryLongPress:
      if (isSummary) {
        confirmDelete_ = static_cast<int16_t>(row);
        invalidate();
      }
      return true;
    default:
      return false;
  }
}

void ChatApp::drawList(Gfx& gfx) {
  Canvas& c = gfx.canvas();
  c.fillRect(0, kAreaTop, theme::kWidth, theme::kContentHeight, theme::kBackground);
  list_.draw(gfx, kAreaTop + 2, theme::kContentHeight - 2, [this](uint16_t i, char* s, size_t n) {
    ListRow r;
    r.hasIcon = true;
    if (i == 0) {
      r.title = "Nova conversa";
      r.icon = Icon::kPlus;
      r.titleColor = theme::kAccent;
      const AiProviderId provider = config_->prefs().provider;
      snprintf(s, n, "%s", AiConfig::modelLabel(config_->model(provider)));
      r.detail = s;
      return r;
    }
    if (i - 1 < summaries_.size()) {
      const ConversationSummary& summary = summaries_[i - 1];
      r.title = summary.title.empty() ? "Sem título" : summary.title.c_str();
      r.icon = Icon::kChat;
      if (confirmDelete_ == static_cast<int16_t>(i)) {
        snprintf(s, n, "pressione para apagar");
        r.detailColor = theme::kError;
      } else {
        relativeTime(summary.updated, s, n);
      }
      r.detail = s[0] != '\0' ? s : nullptr;
      return r;
    }
    r.title = "Sem MicroSD: o histórico não é salvo";
    r.titleColor = theme::kTextFaint;
    r.icon = Icon::kSd;
    return r;
  });
}

// ------------------------------------------------------------------ chat

void ChatApp::newConversation() {
  if (streaming_) {
    services_->apps->toast("Aguarde a resposta terminar", theme::kWarning);
    return;
  }
  conversation_.clear();
  views_.clear();
  pending_.clear();
  page_ = Page::kChat;
  scroll_ = scrollTarget_ = 0;
  follow_ = true;
  menuOpen_ = false;
  invalidate();
}

void ChatApp::openConversation(const ConversationSummary* summary) {
  if (streaming_) return;
  conversation_.clear();
  views_.clear();
  pending_.clear();
  if (!store_->load(summary->id.c_str(), conversation_)) {
    services_->apps->toast("Não foi possível abrir a conversa", theme::kError);
    return;
  }
  page_ = Page::kChat;
  menuOpen_ = false;
  layoutAll();
  scrollToEnd(false);
  invalidate();
}

void ChatApp::layoutView(size_t index) {
  Gfx& gfx = *services_->gfx;
  const ChatMessage& m = conversation_.messages[index];
  View& v = views_[index];
  if (m.role == ChatRole::kUser) {
    v.text.layout(gfx, m.text.data(), m.text.size(), kBubbleMax - 2 * kBubblePad, false);
    v.noticeLines = 0;
    v.height = (m.attachments.empty() ? 0 : 16) + v.text.height() + 2 * 5 + 10;
  } else {
    v.text.layout(gfx, m.text.data(), m.text.size(), kAssistantWidth, true);
    v.noticeLines = countNoticeLines(gfx, m.notice);
    v.follows = follows(index);
    v.height = (v.follows ? 0 : kHeaderHeight) + v.text.height() + (m.text.empty() ? 0 : 4) +
               m.calls.size() * kCallHeight + v.noticeLines * kNoticeLine;
    // The space after an answer belongs to its last message.
    v.height += m.calls.empty() ? (v.follows && v.height == 0 ? 0 : 10) : 4;
  }
}

void ChatApp::relayoutPositions() {
  int16_t y = 6;
  for (View& v : views_) {
    v.top = y;
    y += v.height;
  }
}

void ChatApp::layoutAll() {
  views_.clear();
  views_.resize(conversation_.messages.size());
  for (size_t i = 0; i < views_.size(); ++i) layoutView(i);
  relayoutPositions();
  if (streaming_) {
    streamView_.layout(*services_->gfx, streamText_.data(), streamText_.size(), kAssistantWidth, true);
  }
}

bool ChatApp::follows(size_t index) const {
  const PVector<ChatMessage>& messages = conversation_.messages;
  return index > 0 && index <= messages.size() && messages[index - 1].role == ChatRole::kAssistant &&
         !messages[index - 1].excluded;
}

int16_t ChatApp::streamingHeight() const {
  if (acting_) return 0;  // the lines of the last message tell what is going on
  if (follows(conversation_.messages.size())) return (streamText_.empty() ? 20 : streamView_.height()) + 14;
  return kHeaderHeight + streamView_.height() + 14;
}

int16_t ChatApp::contentHeight() const {
  int16_t height = views_.empty() ? 6 : views_.back().top + views_.back().height;
  if (streaming_) height += streamingHeight();
  return height;
}

void ChatApp::scrollToEnd(bool animate) {
  scrollTarget_ = max<int16_t>(0, contentHeight() - kAreaHeight);
  if (!animate) scroll_ = scrollTarget_;
  follow_ = true;
}

void ChatApp::save() {
  if (!store_->available()) return;
  conversation_.updated = nowSeconds();
  if (!store_->save(conversation_)) {
    services_->apps->toast("Falha ao salvar no MicroSD", theme::kError);
  }
}

void ChatApp::compose(const PString& initial, bool dictated) {
  if (streaming_) return;
  if (reading_) stopReading();
  Keyboard::Options options;
  options.prompt = pending_.empty() ? "Mensagem" : "Mensagem com anexo";
  options.initial = String(initial.c_str());
  options.multiline = true;
  options.maxBytes = 4000;
  options.okLabel = "Enviar";
  options.kind = Keyboard::Kind::kText;
  keyboard_.open(options, [this, dictated](bool accepted, const String& text) {
    if (!accepted) return;
    PString message(text.c_str());
    while (!message.empty() && (message.back() == ' ' || message.back() == '\n')) message.pop_back();
    if (message.empty() && pending_.empty()) return;
    readNext_ = dictated && config_->prefs().speakDictated && config_->hasKey(AiProviderId::kGemini);
    send(message);
  });
  services_->apps->push(&keyboard_);
}

void ChatApp::send(const PString& text) {
  if (ai_->busy()) {
    services_->apps->toast("A IA ainda está respondendo", theme::kWarning);
    return;
  }
  ChatMessage message;
  message.role = ChatRole::kUser;
  message.text = text;
  message.attachments = pending_;
  message.time = nowSeconds();
  if (config_->prefs().actions && services_->toolbox != nullptr && needsContext()) {
    bool first = true;
    for (const ChatMessage& m : conversation_.messages) first = first && m.context.empty();
    message.context = services_->toolbox->context(first);
  }
  if (conversation_.messages.empty()) {
    conversation_.created = message.time;
    PString title = text.empty() && !pending_.empty() ? PString(pending_[0].name) : text;
    for (char& c : title) {
      if (c == '\n') c = ' ';
    }
    if (title.size() > 48) {
      size_t cut = 48;
      while (cut > 0 && (static_cast<uint8_t>(title[cut]) & 0xC0) == 0x80) --cut;
      title.resize(cut);
      title += "…";
    }
    conversation_.title = title;
  }
  pending_.clear();
  conversation_.messages.push_back(std::move(message));
  views_.emplace_back();
  layoutView(views_.size() - 1);
  relayoutPositions();
  save();

  steps_ = 0;
  acting_ = waiting_ = false;
  turnStartedAt_ = millis();
  streaming_ = request();
  if (streaming_) services_->rgb->setActivity(true, theme::kLedAccent);
  scrollToEnd(true);
  invalidate();
}

// The date and hour change: the first message of a conversation takes them
// (with what the device remembers), and later ones when some time passed.
bool ChatApp::needsContext() const {
  for (size_t i = conversation_.messages.size(); i > 0; --i) {
    const ChatMessage& m = conversation_.messages[i - 1];
    if (m.context.empty()) continue;
    const uint32_t now = nowSeconds();
    return now != 0 && (m.time == 0 || now - m.time >= kContextEveryS);
  }
  return true;
}

void ChatApp::addReply(ChatMessage&& message) {
  conversation_.messages.push_back(std::move(message));
  views_.emplace_back();
  layoutView(views_.size() - 1);
  relayoutPositions();
  save();
}

void ChatApp::addFailure(const PString& error) {
  ChatMessage failed;
  failed.role = ChatRole::kAssistant;
  failed.excluded = true;
  failed.notice = error;
  failed.provider.assign(AiConfig::providerSlug(config_->prefs().provider));
  failed.model.assign(config_->model(config_->prefs().provider));
  failed.time = nowSeconds();
  addReply(std::move(failed));
}

bool ChatApp::request() {
  streamText_.clear();
  streamView_.clear();
  lastStreamLayout_ = 0;
  ++steps_;
  if (ai_->startChat(conversation_)) return true;
  const PString error = ai_->reply().error;
  ai_->acknowledge();
  addFailure(error);
  return false;
}

void ChatApp::finishReply() {
  const AiReply& reply = ai_->reply();
  ChatMessage message;
  message.role = ChatRole::kAssistant;
  message.text = reply.text;
  message.provider.assign(AiConfig::providerSlug(ai_->jobProvider()));
  message.model = reply.model.empty() ? ai_->jobModel() : reply.model;
  message.inputTokens = reply.inputTokens;
  message.outputTokens = reply.outputTokens;
  message.time = nowSeconds();
  if (!reply.error.empty()) {
    message.excluded = true;
    message.notice = reply.error;
  } else if (reply.refused) {
    message.excluded = true;
    message.notice = reply.notice;
  } else {
    message.blocks = reply.blocks;
    message.notice = reply.notice;
    message.calls = reply.calls;
    for (ToolCall& call : message.calls) call.label = agent::Toolbox::describe(call.name, call.input);
    if (message.text.empty() && message.calls.empty() && !reply.paused) message.excluded = true;
  }
  const bool act = reply.runCalls && !message.excluded;
  const bool paused = reply.paused && !message.excluded;
  ai_->acknowledge();
  streamText_.clear();
  streamView_.clear();
  addReply(std::move(message));
  if (follow_) scrollToEnd(true);
  invalidate();
  if (act) {
    startActions();
  } else {
    stopActions("Não executada: a resposta foi interrompida antes.");
    if (paused) {
      nextStep();
    } else {
      endTurn();
    }
  }
}

// ----------------------------------------------------------------- actions

void ChatApp::startActions() {
  acting_ = true;
  call_ = 0;
  const ChatMessage& message = conversation_.messages.back();
  services_->toolbox->start(message.calls[0].name, message.calls[0].input);
}

// Gives every call of the last message that did not run its reason.
void ChatApp::stopActions(const char* why) {
  acting_ = false;
  bool changed = false;
  for (ToolCall& call : conversation_.messages.back().calls) {
    if (call.done) continue;
    call.done = call.failed = changed = true;
    call.result.assign(why);
  }
  if (changed) save();
}

void ChatApp::serviceActions() {
  agent::Toolbox& toolbox = *services_->toolbox;
  if (!toolbox.done()) return;
  PVector<ToolCall>& calls = conversation_.messages.back().calls;
  calls[call_].result = toolbox.result();
  calls[call_].failed = toolbox.failed();
  calls[call_].image = toolbox.image();
  if (!toolbox.label().empty()) calls[call_].label = toolbox.label();
  calls[call_].done = true;
  invalidate();
  if (++call_ < calls.size()) {
    toolbox.start(calls[call_].name, calls[call_].input);
    return;
  }
  acting_ = false;
  save();
  nextStep();
}

void ChatApp::nextStep() {
  if (steps_ >= kMaxSteps) {
    conversation_.messages.back().notice.assign("Parei depois de muitos passos. Escreva “continue” para seguir.");
    layoutView(views_.size() - 1);
    save();
    endTurn();
    return;
  }
  waiting_ = ai_->state() != AiService::State::kIdle;  // service() tries again
  if (waiting_) return;
  if (!request()) endTurn();
  if (follow_) scrollToEnd(true);
}

void ChatApp::endTurn() {
  streaming_ = acting_ = waiting_ = false;
  relayoutPositions();
  if (follow_) scrollToEnd(true);
  services_->rgb->setActivity(false, 0);
  if (services_->apps->top() != this) {
    services_->apps->toast("Resposta do chat pronta", theme::kGood);
  } else if (readNext_ && !conversation_.messages.back().excluded) {
    startReading();
  }
  readNext_ = false;
  if (services_->toolbox != nullptr) services_->toolbox->turnEnded();
  invalidate();
}

// ------------------------------------------------------------ reading aloud

int ChatApp::lastReply() const {
  for (size_t i = conversation_.messages.size(); i > 0; --i) {
    const ChatMessage& m = conversation_.messages[i - 1];
    if (m.role == ChatRole::kAssistant && !m.excluded && !m.text.empty()) return static_cast<int>(i - 1);
  }
  return -1;
}

void ChatApp::startReading() {
  const int index = lastReply();
  if (index < 0) return;
  if (ai_->busy()) {
    services_->apps->toast("A IA ainda está ocupada", theme::kWarning);
    return;
  }
  PString text = conversation_.messages[index].text;
  const size_t sources = text.rfind("\n\n*Fontes: ");
  if (sources != PString::npos) text.resize(sources);
  if (!ai_->startSpeech(voice::speakable(text.data(), text.size(), kMaxSpokenBytes))) {
    services_->apps->toast(ai_->reply().error.c_str(), theme::kError, 3500);
    ai_->acknowledge();
    return;
  }
  reading_ = fetching_ = true;
  services_->rgb->setActivity(true, theme::kLedInfo);
  invalidate();
}

void ChatApp::stopReading() {
  services_->speaker->stop();
  services_->rgb->setActivity(false, 0);
  if (fetching_) ai_->cancel();
  reading_ = false;
  if (!fetching_) ai_->releaseAudio();
  invalidate();
}

void ChatApp::serviceReading() {
  if (!reading_ && !fetching_) return;
  if (fetching_ && ai_->finished()) {
    fetching_ = false;
    const PString error = ai_->reply().error;
    ai_->acknowledge();
    if (!reading_) {  // stopped by the user: the sound can go now
      ai_->releaseAudio();
      return;
    }
    if (!error.empty()) {
      stopReading();
      services_->apps->toast(error.c_str(), theme::kError, 3500);
      return;
    }
  }
  if (!reading_) return;
  Speaker& speaker = *services_->speaker;
  const size_t queued = ai_->speech().available();
  if (!speaker.playing()) {
    if (queued >= kSpeechPrebuffer || (!fetching_ && queued > 0)) {
      speaker.setVolume(config_->prefs().volume);
      if (!speaker.playStream(ai_->speech(), voice::kSpeechRate)) {
        stopReading();
        services_->apps->toast(speaker.error(), theme::kError);
      } else {
        services_->rgb->setActivity(true, theme::kLedAccent);
      }
    } else if (!fetching_) {
      stopReading();  // all of it has been heard
    }
    return;
  }
  if (!fetching_ && queued == 0) speaker.finishStream();
  speaker.tick();
}

bool ChatApp::handleChat(const InputEvent& event) {
  if (reading_ && !menuOpen_ && !blockSheet_.isOpen() &&
      (event.type == InputEventType::kPrimaryClick || event.type == InputEventType::kBackClick)) {
    stopReading();
    return true;
  }
  const int chosen = blockSheet_.handle(event);
  if (chosen != Sheet::kIgnored) {
    if (chosen >= 0 && static_cast<size_t>(chosen) < blocks_.size()) {
      const size_t index = static_cast<size_t>(chosen);
      viewer_.open(blocks_[index], index + 1, actions_, [this](size_t number) {
        const PString name = codeblocks::suggestedName(blocks_[number - 1], number);
        PString suggestion("No arquivo `");
        suggestion += name;
        suggestion += "`, ";
        compose(suggestion);
      });
      services_->apps->push(&viewer_);
    }
    invalidate();
    return true;
  }
  if (menuOpen_) {
    if (menu_.handle(event)) {
      confirmDeleteChat_ = false;
      invalidate();
      return true;
    }
    switch (event.type) {
      case InputEventType::kPrimaryClick:
        activateMenu(menuItem(static_cast<uint8_t>(menu_.selected())));
        break;
      case InputEventType::kBackClick:
      case InputEventType::kPrimaryLongPress:
        menuOpen_ = false;
        break;
      default:
        return false;  // back long press: home
    }
    invalidate();
    return true;
  }

  switch (event.type) {
    case InputEventType::kRotateClockwise:
    case InputEventType::kRotateCounterClockwise: {
      const int16_t maxScroll = max<int16_t>(0, contentHeight() - kAreaHeight);
      scrollTarget_ += event.type == InputEventType::kRotateClockwise ? kScrollStep : -kScrollStep;
      scrollTarget_ = constrain(scrollTarget_, 0.0f, static_cast<float>(maxScroll));
      follow_ = scrollTarget_ >= maxScroll - 1;
      invalidate();
      return true;
    }
    case InputEventType::kPrimaryClick:
      if (streaming_) {
        services_->apps->toast("Respondendo… (botão cancela)", theme::kWarning);
      } else {
        compose(PString());
      }
      return true;
    case InputEventType::kPrimaryLongPress:
      openMenu();
      return true;
    case InputEventType::kBackClick:
      if (acting_ || waiting_) {
        services_->toolbox->cancel();
        stopActions("Cancelado pela pessoa.");
        endTurn();
      } else if (streaming_) {
        ai_->cancel();
        services_->apps->toast("Cancelando…");
      } else {
        showList();
      }
      return true;
    default:
      return false;
  }
}

void ChatApp::drawMessage(Gfx& gfx, size_t index, int16_t y, int16_t clipTop, int16_t clipBottom) {
  Canvas& c = gfx.canvas();
  const ChatMessage& m = conversation_.messages[index];
  const View& v = views_[index];
  if (m.role == ChatRole::kUser) {
    int16_t top = y;
    if (!m.attachments.empty()) {
      char names[96];
      size_t used = 0;
      names[0] = '\0';
      for (const ChatAttachment& a : m.attachments) {
        used += snprintf(names + used, sizeof(names) - used, "%s%s", used == 0 ? "" : ", ", a.name.c_str());
        if (used >= sizeof(names) - 1) break;
      }
      gfx.icon(Icon::kAttach, theme::kWidth - kSideMargin - 6, top + 7, 12, theme::kAccent);
      gfx.textFit(names, theme::kWidth - kSideMargin - 16, top, 220, Font::kSmall, theme::kTextMuted, TR_DATUM);
      top += 16;
    }
    const int16_t width = min<int16_t>(kBubbleMax, v.text.contentWidth() + 2 * kBubblePad);
    const int16_t x = theme::kWidth - kSideMargin - width;
    c.fillSmoothRoundRect(x, top, width, v.text.height() + 10, 12, theme::kUserBubble);
    v.text.draw(gfx, x + kBubblePad, top + 6, clipTop, clipBottom, theme::kText);
    return;
  }

  // Assistant: provider header, Markdown body, notice.
  int16_t top = y;
  if (!v.follows) {
    const bool gemini = m.provider == "gemini";
    drawAuthor(gfx, gemini, y, false);
    char header[80];
    snprintf(header, sizeof(header), "%s · %s", gemini ? "Gemini" : "Claude",
             AiConfig::modelLabel(m.model.c_str()));
    gfx.textFit(header, kSideMargin + 18, y, 190, Font::kSmall, theme::kTextMuted);
    // Of the whole answer, with the steps in between.
    uint32_t sent = 0;
    uint32_t written = 0;
    for (size_t i = index; i < views_.size() && (i == index || views_[i].follows); ++i) {
      sent += conversation_.messages[i].inputTokens;
      written += conversation_.messages[i].outputTokens;
    }
    if (written > 0) {
      char in[12];
      char out[12];
      shortCount(sent, in, sizeof(in));
      shortCount(written, out, sizeof(out));
      char tokens[32];
      snprintf(tokens, sizeof(tokens), "↑%s ↓%s", in, out);
      gfx.text(tokens, theme::kWidth - kSideMargin, y, Font::kSmall, theme::kTextFaint, TR_DATUM);
    }
    top += kHeaderHeight;
  }
  v.text.draw(gfx, kSideMargin, top, clipTop, clipBottom, m.excluded ? theme::kTextMuted : theme::kText);
  top += v.text.height() + (m.text.empty() ? 0 : 4);
  drawCalls(gfx, m, top, clipTop, clipBottom);
  top += m.calls.size() * kCallHeight;
  if (v.noticeLines > 0) {
    char line[120];
    size_t used = 0;
    const uint16_t color = m.excluded ? theme::kError : theme::kWarning;
    for (uint8_t row = 0; row < v.noticeLines && used < m.notice.size(); ++row) {
      const size_t step = gfx.wrapLine(m.notice.c_str() + used, Font::kSmall, kAssistantWidth, line, sizeof(line));
      if (step == 0) break;
      gfx.text(line, kSideMargin, top, Font::kSmall, color);
      used += step;
      top += kNoticeLine;
    }
  }
}

// "✓ Lembrete: tirar o bolo", one line for each thing done.
void ChatApp::drawCalls(Gfx& gfx, const ChatMessage& message, int16_t y, int16_t clipTop, int16_t clipBottom) {
  const bool running = acting_ && &message == &conversation_.messages.back();
  for (size_t i = 0; i < message.calls.size(); ++i, y += kCallHeight) {
    if (y + kCallHeight < clipTop || y > clipBottom) continue;
    const ToolCall& call = message.calls[i];
    const int16_t cx = kSideMargin + 6;
    const int16_t cy = y + 8;
    if (call.done) {
      gfx.icon(call.failed ? Icon::kCross : Icon::kCheck, cx, cy, 12, call.failed ? theme::kError : theme::kGood);
    } else if (running && i == call_) {
      gfx.spinner(cx, cy, 5, theme::kAccent);
    } else {
      gfx.canvas().fillSmoothCircle(cx, cy, 2, theme::kTextFaint);
    }
    gfx.textFit(call.label.empty() ? call.name.c_str() : call.label.c_str(), kSideMargin + 18, y,
                kAssistantWidth - 18, Font::kSmall, call.done && !call.failed ? theme::kTextMuted : theme::kText);
  }
}

void ChatApp::drawAuthor(Gfx& gfx, bool gemini, int16_t y, bool working) {
  if (gemini) {
    gfx.icon(Icon::kAi, kSideMargin + 6, y + 8, 12, theme::kInfo);
  } else {
    gfx.spark(kSideMargin + 6, y + 8, 6, theme::kAccent, working);
  }
}

void ChatApp::drawStreaming(Gfx& gfx, int16_t y, int16_t clipTop, int16_t clipBottom) {
  if (acting_) return;
  const bool gemini = ai_->jobProvider() == AiProviderId::kGemini;
  if (follows(conversation_.messages.size()) && !streamText_.empty()) {
    streamView_.draw(gfx, kSideMargin, y, clipTop, clipBottom, theme::kText);
    return;
  }
  drawAuthor(gfx, gemini, y, true);
  if (streamText_.empty()) {
    // "Matutando…" with a highlight running through the word.
    char word[40];
    snprintf(word, sizeof(word), "%s…", thinkingWord(millis() - ai_->startedAt()));
    int16_t x = kSideMargin + 18;
    const size_t length = strlen(word);
    const float head = (millis() % 1500) / 1500.0f * 1.6f - 0.3f;
    size_t index = 0;
    while (index < length) {
      const size_t from = index;
      utf8::decode(word, length, index);
      const float distance = fabsf(from / static_cast<float>(length) - head);
      const uint8_t glow = static_cast<uint8_t>(255 * max(0.0f, 1.0f - distance * 4.0f));
      gfx.textN(word + from, index - from, x, y - 3, Font::kBody,
                Canvas::alphaBlend(glow, theme::kText, gemini ? theme::kInfo : theme::kAccent));
      x += gfx.measure(word + from, index - from, Font::kBody);
    }
    return;
  }
  char header[80];
  snprintf(header, sizeof(header), "%s · %s", gemini ? "Gemini" : "Claude",
           AiConfig::modelLabel(ai_->jobModel().c_str()));
  gfx.textFit(header, kSideMargin + 18, y, 190, Font::kSmall, theme::kTextMuted);
  streamView_.draw(gfx, kSideMargin, y + kHeaderHeight, clipTop, clipBottom, theme::kText);
}

void ChatApp::drawEmpty(Gfx& gfx) {
  const int16_t cx = theme::kWidth / 2;
  const AiProviderId provider = config_->prefs().provider;
  mascot_.draw(gfx, cx, kAreaTop + 50, 4);
  gfx.text("Pergunte qualquer coisa", cx, kAreaTop + 58, Font::kTitle, theme::kText, TC_DATUM);
  const char* warning = nullptr;
  if (!config_->hasKey(provider)) {
    warning = "Configure a chave em Configurações → IA";
  } else if (!services_->wifi->connected()) {
    warning = "Sem Wi-Fi: conecte em Configurações → Wi-Fi";
  }
  if (warning != nullptr) {
    gfx.text(warning, cx, kAreaTop + 90, Font::kSmall, theme::kWarning, TC_DATUM);
    return;
  }
  char line[80];
  snprintf(line, sizeof(line), "%s · %s", AiConfig::providerName(provider),
           AiConfig::modelLabel(config_->model(provider)));
  gfx.badge(line, cx, kAreaTop + 88, theme::kSurface, theme::kTextMuted, TC_DATUM);
}

void ChatApp::drawFooter(Gfx& gfx) {
  Canvas& c = gfx.canvas();
  c.fillRect(0, kAreaBottom, theme::kWidth, kFooterHeight, theme::kBackground);
  if (streaming_) {
    char status[64];
    const char* hint = acting_ ? services_->toolbox->hint() : "";
    if (hint[0] != '\0') {
      snprintf(status, sizeof(status), "%s", hint);
    } else {
      snprintf(status, sizeof(status), "%s · %lu s", acting_ ? "agindo…" : AiService::stateLabel(ai_->state()),
               static_cast<unsigned long>((millis() - turnStartedAt_) / 1000));
    }
    constexpr int16_t kCancelWidth = 100;  // "botão: cancelar" and a gap
    gfx.textFit(status, kSideMargin, kAreaBottom + 9, theme::kWidth - 2 * kSideMargin - kCancelWidth, Font::kSmall,
                hint[0] != '\0' ? theme::kText : theme::kTextMuted);
    gfx.hint("botão: cancelar", kAreaBottom + 8, TR_DATUM, theme::kWidth - kSideMargin);
    return;
  }
  if (reading_) {
    const bool sounding = services_->speaker->playing();
    gfx.icon(Icon::kSpeaker, kSideMargin + 7, kAreaBottom + 16, 14, sounding ? theme::kAccent : theme::kTextFaint);
    gfx.text(sounding ? "Lendo em voz alta" : "Preparando a voz…", kSideMargin + 20, kAreaBottom + 9, Font::kSmall,
             theme::kTextMuted);
    gfx.hint("clique: parar", kAreaBottom + 8, TR_DATUM, theme::kWidth - kSideMargin);
    return;
  }
  // The message field: press to write.
  const int16_t y = kAreaBottom + 2;
  constexpr int16_t h = 23;
  c.fillSmoothRoundRect(8, y, theme::kWidth - 16, h, 11, theme::kSurface);
  int16_t x = 20;
  if (!pending_.empty()) {
    char attached[16];
    snprintf(attached, sizeof(attached), "%u", static_cast<unsigned>(pending_.size()));
    gfx.icon(Icon::kAttach, x + 5, y + h / 2, 14, theme::kAccent);
    gfx.text(attached, x + 15, y + 4, Font::kSmall, theme::kAccent);
    x += 28;
  }
  gfx.text(conversation_.messages.empty() ? "Escrever mensagem…" : "Responder…", x, y + 4, Font::kSmall,
           theme::kTextMuted);
  c.fillSmoothCircle(theme::kWidth - 20, y + h / 2, 8.5f, theme::kAccent);
  gfx.icon(Icon::kSend, theme::kWidth - 20, y + h / 2, 12, theme::kAccentInk);
  gfx.text("segure: menu", theme::kWidth - 36, y + 4, Font::kSmall, theme::kTextFaint, TR_DATUM);
}

void ChatApp::drawChat(Gfx& gfx) {
  Canvas& c = gfx.canvas();
  c.fillRect(0, kAreaTop, theme::kWidth, theme::kContentHeight, theme::kBackground);

  // Smooth scrolling toward the target.
  const uint32_t now = millis();
  const float dt = min(0.1f, (now - lastStep_) / 1000.0f);
  lastStep_ = now;
  scroll_ += (scrollTarget_ - scroll_) * (1.0f - expf(-dt * 15.0f));
  if (fabsf(scrollTarget_ - scroll_) < 0.5f) scroll_ = scrollTarget_;

  if (conversation_.messages.empty() && !streaming_) {
    drawEmpty(gfx);
  } else {
    c.setViewport(0, kAreaTop, theme::kWidth, kAreaHeight, false);
    const int16_t base = kAreaTop - static_cast<int16_t>(scroll_);
    for (size_t i = 0; i < views_.size(); ++i) {
      const int16_t y = base + views_[i].top;
      if (y + views_[i].height < kAreaTop) continue;
      if (y > kAreaBottom) break;
      drawMessage(gfx, i, y, kAreaTop, kAreaBottom);
    }
    if (streaming_) {
      const int16_t y = base + (views_.empty() ? 6 : views_.back().top + views_.back().height);
      if (y < kAreaBottom) drawStreaming(gfx, y, kAreaTop, kAreaBottom);
    }
    c.resetViewport();
    // Text dissolves at the edges instead of being cut.
    if (scroll_ > 1.0f) c.fadeRows(0, kAreaTop, theme::kWidth, 8, theme::kBackground, true);
    if (scroll_ < contentHeight() - kAreaHeight - 1) {
      c.fadeRows(0, kAreaBottom - 8, theme::kWidth, 8, theme::kBackground, false);
    }
    gfx.scrollbar(theme::kWidth - 5, kAreaTop + 2, kAreaHeight - 4, contentHeight(), kAreaHeight,
                  static_cast<int32_t>(scroll_));
  }
  drawFooter(gfx);
  if (menuOpen_) drawMenu(gfx);
}

// ------------------------------------------------------------------ menu

void ChatApp::collectBlocks() {
  blocks_.clear();
  for (const ChatMessage& message : conversation_.messages) {
    if (message.role != ChatRole::kAssistant || message.excluded) continue;
    codeblocks::extract(message.text.data(), message.text.size(), blocks_);
  }
}

void ChatApp::openBlocks() {
  blockSheet_.open("Blocos de código");
  const size_t count = std::min<size_t>(blocks_.size(), Sheet::kMaxItems);
  for (size_t i = 0; i < count; ++i) {
    const size_t index = blocks_.size() - 1 - i;  // newest first
    const CodeBlock& block = blocks_[index];
    const PString name = codeblocks::suggestedName(block, index + 1);
    char title[40];
    snprintf(title, sizeof(title), "[%u] %s", static_cast<unsigned>(index + 1), name.c_str());
    char detail[28];
    snprintf(detail, sizeof(detail), "%u linha%s", static_cast<unsigned>(block.lines),
             block.lines == 1 ? "" : "s");
    blockSheet_.add(static_cast<int>(index), Icon::kCode, title, detail);
  }
  invalidate();
}

void ChatApp::openMenu() {
  collectBlocks();
  menuOpen_ = true;
  confirmDeleteChat_ = false;
  menuOpenedAt_ = millis();
  menu_.reset(menuCount());
  invalidate();
}

uint8_t ChatApp::menuCount() const {
  uint8_t count = 6;  // write, dictate, attach, provider, model, new chat
  if (!pending_.empty()) ++count;
  if (!blocks_.empty()) ++count;
  if (lastReply() >= 0) ++count;
  if (!conversation_.messages.empty()) count += 2;  // rename, delete
  return count;
}

ChatApp::MenuItem ChatApp::menuItem(uint8_t row) const {
  static const MenuItem kOrder[] = {kWrite, kCodeBlocks, kDictate, kReadAloud, kAttach, kClearAttachments,
                                    kProvider, kModel, kNewChat, kRename, kDeleteChat};
  uint8_t visible = 0;
  for (MenuItem item : kOrder) {
    if (item == kClearAttachments && pending_.empty()) continue;
    if (item == kCodeBlocks && blocks_.empty()) continue;
    if (item == kReadAloud && lastReply() < 0) continue;
    if ((item == kDeleteChat || item == kRename) && conversation_.messages.empty()) continue;
    if (visible == row) return item;
    ++visible;
  }
  return kWrite;
}

void ChatApp::attachFile() {
  if (!services_->storage->isMounted()) {
    services_->apps->toast("Insira um MicroSD para anexar arquivos", theme::kWarning);
    return;
  }
  if (pending_.size() >= kMaxAttachments) {
    services_->apps->toast("Até 4 anexos por mensagem", theme::kWarning);
    return;
  }
  picker_.open(
      "Anexar arquivo", "/T-EMBED-AI",
      [](const char* name) {
        const char* mime = mimeForPath(name);
        return mime != nullptr && strncmp(mime, "audio/", 6) != 0;
      },
      [this](const PString& path, uint32_t size) {
        const char* mime = mimeForPath(path.c_str());
        if (mime == nullptr) return;
        const bool text = strncmp(mime, "text/", 5) == 0;
        if (size == 0 || size > (text ? kMaxTextAttachment : kMaxBinaryAttachment)) {
          services_->apps->toast(text ? "Texto acima de 64 KB" : "Arquivo acima de 4 MB", theme::kError);
          return;
        }
        ChatAttachment attachment;
        attachment.path = path;
        attachment.name.assign(baseName(path));
        attachment.mime.assign(mime);
        attachment.size = size;
        pending_.push_back(std::move(attachment));
        char message[64];
        snprintf(message, sizeof(message), "Anexado: %s", baseName(path));
        services_->apps->toast(message, theme::kGood);
        invalidate();
      });
  services_->apps->push(&picker_);
}

void ChatApp::renameConversation() {
  Keyboard::Options options;
  options.prompt = "Nome da conversa";
  options.kind = Keyboard::Kind::kText;
  options.initial = String(conversation_.title.c_str());
  options.maxBytes = 60;
  keyboard_.open(options, [this](bool accepted, const String& text) {
    if (!accepted) return;
    PString title(text.c_str());
    while (!title.empty() && title.back() == ' ') title.pop_back();
    if (title.empty()) return;
    conversation_.title = title;
    save();
    services_->apps->toast("Conversa renomeada", theme::kGood);
  });
  services_->apps->push(&keyboard_);
}

void ChatApp::dictate() {
  if (streaming_ || ai_->busy()) {
    services_->apps->toast("Aguarde a resposta terminar", theme::kWarning);
    return;
  }
  voice_.open([this](const PString& text) { compose(text, true); });
  services_->apps->push(&voice_);
}

void ChatApp::activateMenu(MenuItem item) {
  const AiProviderId provider = config_->prefs().provider;
  switch (item) {
    case kWrite:
      menuOpen_ = false;
      compose(PString());
      break;
    case kCodeBlocks:
      menuOpen_ = false;
      openBlocks();
      break;
    case kDictate:
      menuOpen_ = false;
      dictate();
      break;
    case kReadAloud:
      menuOpen_ = false;
      if (reading_) {
        stopReading();
      } else {
        startReading();
      }
      break;
    case kAttach:
      menuOpen_ = false;
      attachFile();
      break;
    case kClearAttachments:
      pending_.clear();
      menu_.setCount(menuCount());
      services_->apps->toast("Anexos removidos");
      break;
    case kProvider: {
      const AiProviderId next = provider == AiProviderId::kClaude ? AiProviderId::kGemini : AiProviderId::kClaude;
      config_->prefs().provider = next;
      config_->save();
      if (!config_->hasKey(next)) {
        services_->apps->toast("Sem chave para este provedor", theme::kWarning);
      }
      break;
    }
    case kModel: {
      const bool claude = provider == AiProviderId::kClaude;
      const AiModelPreset* presets = claude ? AiConfig::kClaudePresets : AiConfig::kGeminiPresets;
      const uint8_t count = claude ? AiConfig::kClaudePresetCount : AiConfig::kGeminiPresetCount;
      uint8_t current = 0;
      while (current < count && strcmp(presets[current].id, config_->model(provider)) != 0) ++current;
      const uint8_t next = current >= count ? 0 : (current + 1) % count;
      config_->setModel(provider, presets[next].id);
      config_->save();
      break;
    }
    case kNewChat:
      newConversation();
      break;
    case kRename:
      menuOpen_ = false;
      renameConversation();
      break;
    case kDeleteChat:
      if (streaming_) {
        services_->apps->toast("Aguarde a resposta terminar", theme::kWarning);
        break;
      }
      if (!confirmDeleteChat_) {
        confirmDeleteChat_ = true;
        break;
      }
      if (!conversation_.id.empty()) store_->remove(conversation_.id.c_str());
      services_->apps->toast("Conversa apagada");
      showList();
      break;
  }
  invalidate();
}

void ChatApp::drawMenu(Gfx& gfx) {
  const float t = ease::outCubic(ease::progress(menuOpenedAt_, theme::kSheetMs));
  const int16_t rows = menuCount();
  const int16_t height = min<int16_t>(rows * ListView::kRowHeight + 12, theme::kContentHeight - 4);
  const int16_t top = theme::kHeight - static_cast<int16_t>(height * t);
  overlay::scrim(gfx, t);
  gfx.card(0, top, theme::kWidth, height + 14, theme::kSurface, theme::kSurface, 14);
  menu_.draw(gfx, top + 6, height - 12, [this](uint16_t i, char* s, size_t n) {
    ListRow r;
    r.hasIcon = true;
    const AiProviderId provider = config_->prefs().provider;
    switch (menuItem(static_cast<uint8_t>(i))) {
      case kWrite:
        r.title = "Escrever mensagem";
        r.icon = Icon::kKeyboard;
        break;
      case kCodeBlocks:
        r.title = "Blocos de código";
        r.icon = Icon::kCode;
        snprintf(s, n, "%u", static_cast<unsigned>(blocks_.size()));
        r.detail = s;
        r.detailColor = theme::kAccent;
        break;
      case kDictate:
        r.title = "Ditar por voz";
        r.icon = Icon::kMic;
        snprintf(s, n, "Gemini");
        r.detail = s;
        break;
      case kReadAloud:
        r.title = reading_ ? "Parar a leitura" : "Ouvir a resposta";
        r.icon = Icon::kSpeaker;
        snprintf(s, n, "%s", config_->voice().id);
        r.detail = s;
        break;
      case kAttach:
        r.title = "Anexar arquivo";
        r.icon = Icon::kFolder;
        if (!pending_.empty()) {
          snprintf(s, n, "%u", static_cast<unsigned>(pending_.size()));
          r.detail = s;
        }
        break;
      case kClearAttachments:
        r.title = "Remover anexos";
        r.icon = Icon::kTrash;
        break;
      case kProvider:
        r.title = "Provedor";
        r.icon = Icon::kAi;
        snprintf(s, n, "%s", AiConfig::providerName(provider));
        r.detail = s;
        r.detailColor = theme::kAccent;
        break;
      case kModel:
        r.title = "Modelo";
        r.icon = Icon::kSettings;
        snprintf(s, n, "%s", AiConfig::modelLabel(config_->model(provider)));
        r.detail = s;
        break;
      case kNewChat:
        r.title = "Nova conversa";
        r.icon = Icon::kPlus;
        break;
      case kRename:
        r.title = "Renomear conversa";
        r.icon = Icon::kEditor;
        break;
      case kDeleteChat:
        r.title = "Apagar conversa";
        r.icon = Icon::kTrash;
        r.titleColor = theme::kError;
        if (confirmDeleteChat_) {
          snprintf(s, n, "pressione de novo");
          r.detail = s;
          r.detailColor = theme::kError;
        }
        break;
    }
    return r;
  });
}

// ------------------------------------------------------------------ app

bool ChatApp::handle(const InputEvent& event) {
  return page_ == Page::kList ? handleList(event) : handleChat(event);
}

void ChatApp::tick() {}

void ChatApp::service() {
  serviceReading();
  if (!streaming_) return;
  if (acting_) {
    serviceActions();
    return;
  }
  if (waiting_) {
    if (ai_->state() == AiService::State::kIdle) nextStep();
    return;
  }
  const bool grew = ai_->takeText(streamText_) > 0;
  if (grew && millis() - lastStreamLayout_ > 90) {
    streamView_.layout(*services_->gfx, streamText_.data(), streamText_.size(), kAssistantWidth, true);
    lastStreamLayout_ = millis();
    if (follow_) scrollTarget_ = max<int16_t>(0, contentHeight() - kAreaHeight);
  }
  if (ai_->finished()) finishReply();
}

void ChatApp::draw(Gfx& gfx) {
  if (page_ == Page::kList) {
    drawList(gfx);
  } else {
    drawChat(gfx);
    blockSheet_.draw(gfx);
  }
}
