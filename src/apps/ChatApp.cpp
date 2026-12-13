#include "apps/ChatApp.h"

#include <time.h>

#include "ai/AiConfig.h"
#include "ai/AiProvider.h"
#include "ai/AiService.h"
#include "core/AppManager.h"
#include "hardware/Microphone.h"
#include "hardware/Rgb.h"
#include "hardware/Storage.h"
#include "services/WiFiService.h"

namespace {
constexpr int16_t kAreaTop = theme::kContentTop;
constexpr int16_t kFooterHeight = 18;
constexpr int16_t kAreaBottom = theme::kHeight - kFooterHeight;
constexpr int16_t kAreaHeight = kAreaBottom - kAreaTop;
constexpr int16_t kSideMargin = 10;
constexpr int16_t kAssistantWidth = theme::kWidth - 2 * kSideMargin;
constexpr int16_t kBubbleMax = 240;
constexpr int16_t kBubblePad = 8;
constexpr int16_t kHeaderHeight = 16;
constexpr int16_t kNoticeLine = 15;
constexpr int16_t kScrollStep = 36;
constexpr size_t kMaxAttachments = 4;
constexpr uint32_t kMaxBinaryAttachment = 4UL * 1024UL * 1024UL;
constexpr uint32_t kMaxTextAttachment = 64UL * 1024UL;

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
  if (page_ == Page::kList) return "Chat IA";
  const AiProviderId provider = config_->prefs().provider;
  snprintf(title_, sizeof(title_), "%s · %s", AiConfig::providerName(provider),
           AiConfig::modelLabel(config_->model(provider)));
  return title_;
}

bool ChatApp::animating() const {
  if (page_ == Page::kList) return list_.animating();
  return streaming_ || menu_.animating() || blockSheet_.animating() || fabsf(scroll_ - scrollTarget_) > 0.5f ||
         (menuOpen_ && millis() - menuOpenedAt_ < 200);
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
  TFT_eSprite& c = gfx.canvas();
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
    v.height = (m.attachments.empty() ? 0 : 16) + v.text.height() + 2 * 6 + 8;
  } else {
    v.text.layout(gfx, m.text.data(), m.text.size(), kAssistantWidth, true);
    v.noticeLines = countNoticeLines(gfx, m.notice);
    v.height = kHeaderHeight + v.text.height() + (m.text.empty() ? 0 : 4) +
               v.noticeLines * kNoticeLine + 10;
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

int16_t ChatApp::streamingHeight() const {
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

void ChatApp::compose(const PString& initial) {
  if (streaming_) return;
  Keyboard::Options options;
  options.prompt = pending_.empty() ? "Mensagem" : "Mensagem com anexo";
  options.initial = String(initial.c_str());
  options.multiline = true;
  options.maxBytes = 4000;
  options.okLabel = "Enviar";
  keyboard_.open(options, [this](bool accepted, const String& text) {
    if (!accepted) return;
    PString message(text.c_str());
    while (!message.empty() && (message.back() == ' ' || message.back() == '\n')) message.pop_back();
    if (message.empty() && pending_.empty()) return;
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

  if (!ai_->startChat(conversation_)) {
    ChatMessage failed;
    failed.role = ChatRole::kAssistant;
    failed.excluded = true;
    failed.notice = ai_->reply().error;
    failed.provider.assign(AiConfig::providerSlug(config_->prefs().provider));
    failed.model.assign(config_->model(config_->prefs().provider));
    failed.time = nowSeconds();
    ai_->acknowledge();
    conversation_.messages.push_back(std::move(failed));
    views_.emplace_back();
    layoutView(views_.size() - 1);
    relayoutPositions();
    save();
    scrollToEnd(true);
    invalidate();
    return;
  }
  streaming_ = true;
  streamText_.clear();
  streamView_.clear();
  lastStreamLayout_ = 0;
  scrollToEnd(true);
  services_->rgb->setActivity(true, 0xE8825A);
  invalidate();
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
    if (message.text.empty()) message.excluded = true;
  }
  ai_->acknowledge();
  streaming_ = false;
  streamText_.clear();
  streamView_.clear();
  conversation_.messages.push_back(std::move(message));
  views_.emplace_back();
  layoutView(views_.size() - 1);
  relayoutPositions();
  save();
  if (follow_) scrollToEnd(true);
  services_->rgb->setActivity(false, 0);
  if (services_->apps->top() != this) services_->apps->toast("Resposta do chat pronta", theme::kGood);
  invalidate();
}

bool ChatApp::handleChat(const InputEvent& event) {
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
      if (streaming_) {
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
  TFT_eSprite& c = gfx.canvas();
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
      gfx.icon(Icon::kFolder, theme::kWidth - kSideMargin - 6, top + 7, 11, theme::kAccent, theme::kBackground);
      gfx.textFit(names, theme::kWidth - kSideMargin - 16, top, 220, Font::kSmall, theme::kTextMuted, TR_DATUM);
      top += 16;
    }
    const int16_t width = min<int16_t>(kBubbleMax, v.text.contentWidth() + 2 * kBubblePad);
    const int16_t x = theme::kWidth - kSideMargin - width;
    c.fillSmoothRoundRect(x, top, width, v.text.height() + 12, 9, theme::kUserBubble, theme::kBackground);
    v.text.draw(gfx, x + kBubblePad, top + 6, clipTop, clipBottom, theme::kText);
    return;
  }

  // Assistant: provider header, Markdown body, notice.
  const bool gemini = m.provider == "gemini";
  c.fillSmoothCircle(kSideMargin + 3, y + 7, 3, gemini ? theme::kInfo : theme::kAccent, theme::kBackground);
  char header[80];
  snprintf(header, sizeof(header), "%s · %s", gemini ? "Gemini" : "Claude",
           AiConfig::modelLabel(m.model.c_str()));
  gfx.textFit(header, kSideMargin + 12, y, 200, Font::kSmall, theme::kTextFaint);
  if (m.outputTokens > 0) {
    char in[12];
    char out[12];
    shortCount(m.inputTokens, in, sizeof(in));
    shortCount(m.outputTokens, out, sizeof(out));
    char tokens[32];
    snprintf(tokens, sizeof(tokens), "↑%s ↓%s", in, out);
    gfx.text(tokens, theme::kWidth - kSideMargin, y, Font::kSmall, theme::kTextFaint, TR_DATUM);
  }
  int16_t top = y + kHeaderHeight;
  v.text.draw(gfx, kSideMargin, top, clipTop, clipBottom, m.excluded ? theme::kTextMuted : theme::kText);
  top += v.text.height() + (m.text.empty() ? 0 : 4);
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

void ChatApp::drawStreaming(Gfx& gfx, int16_t y, int16_t clipTop, int16_t clipBottom) {
  TFT_eSprite& c = gfx.canvas();
  const bool gemini = ai_->jobProvider() == AiProviderId::kGemini;
  const float pulse = 0.5f + 0.5f * sinf(millis() / 180.0f);
  const uint16_t dot = c.alphaBlend(static_cast<uint8_t>(90 + 165 * pulse),
                                    gemini ? theme::kInfo : theme::kAccent, theme::kBackground);
  c.fillSmoothCircle(kSideMargin + 3, y + 7, 3, dot, theme::kBackground);
  char header[80];
  snprintf(header, sizeof(header), "%s · %s", gemini ? "Gemini" : "Claude",
           AiConfig::modelLabel(ai_->jobModel().c_str()));
  gfx.textFit(header, kSideMargin + 12, y, 200, Font::kSmall, theme::kTextFaint);
  const int16_t top = y + kHeaderHeight;
  streamView_.draw(gfx, kSideMargin, top, clipTop, clipBottom, theme::kText);
  if (streamText_.empty()) {
    // Three bouncing dots while the model thinks.
    for (uint8_t i = 0; i < 3; ++i) {
      const float phase = sinf(millis() / 160.0f - i * 0.9f);
      const int16_t dy = static_cast<int16_t>(phase > 0 ? -3 * phase : 0);
      c.fillSmoothCircle(kSideMargin + 6 + i * 11, top + 8 + dy, 3, theme::kTextMuted, theme::kBackground);
    }
  }
}

void ChatApp::drawEmpty(Gfx& gfx) {
  const int16_t cx = theme::kWidth / 2;
  const AiProviderId provider = config_->prefs().provider;
  gfx.icon(Icon::kChat, cx, 50, 34, theme::kAccent, theme::kBackground);
  gfx.text("Pergunte qualquer coisa", cx, 74, Font::kTitle, theme::kText, TC_DATUM);
  char line[80];
  snprintf(line, sizeof(line), "%s · %s", AiConfig::providerName(provider),
           AiConfig::modelLabel(config_->model(provider)));
  const int16_t w = gfx.textWidth(line, Font::kSmall) + 20;
  gfx.pill(cx - w / 2, 100, w, 18, theme::kSurfaceHigh);
  gfx.text(line, cx, 102, Font::kSmall, theme::kTextMuted, TC_DATUM);
  const char* warning = nullptr;
  if (!config_->hasKey(provider)) {
    warning = "Configure a chave em Configurações → IA";
  } else if (!services_->wifi->connected()) {
    warning = "Sem Wi-Fi: conecte em Configurações → Wi-Fi";
  }
  if (warning != nullptr) gfx.text(warning, cx, 126, Font::kSmall, theme::kWarning, TC_DATUM);
}

void ChatApp::drawFooter(Gfx& gfx) {
  TFT_eSprite& c = gfx.canvas();
  c.fillRect(0, kAreaBottom, theme::kWidth, kFooterHeight, theme::kBackground);
  c.drawFastHLine(kSideMargin, kAreaBottom, theme::kWidth - 2 * kSideMargin, theme::kBorder);
  const int16_t y = kAreaBottom + 3;
  if (streaming_) {
    gfx.spinner(kSideMargin + 6, kAreaBottom + 9, 5, theme::kAccent, theme::kBackground);
    char status[48];
    snprintf(status, sizeof(status), "%s %lus", AiService::stateLabel(ai_->state()),
             static_cast<unsigned long>((millis() - ai_->startedAt()) / 1000));
    gfx.text(status, kSideMargin + 18, y, Font::kSmall, theme::kTextMuted);
    gfx.text("botão: cancelar", theme::kWidth - kSideMargin, y, Font::kSmall, theme::kTextFaint, TR_DATUM);
    return;
  }
  if (!pending_.empty()) {
    char attached[32];
    snprintf(attached, sizeof(attached), "%u anexo(s)", static_cast<unsigned>(pending_.size()));
    gfx.icon(Icon::kFolder, kSideMargin + 6, kAreaBottom + 9, 11, theme::kAccent, theme::kBackground);
    gfx.text(attached, kSideMargin + 16, y, Font::kSmall, theme::kAccent);
  }
  gfx.text("clique: escrever · segure: menu", theme::kWidth - kSideMargin, y, Font::kSmall,
           theme::kTextFaint, TR_DATUM);
}

void ChatApp::drawChat(Gfx& gfx) {
  TFT_eSprite& c = gfx.canvas();
  c.fillRect(0, kAreaTop, theme::kWidth, theme::kContentHeight, theme::kBackground);

  // Smooth scrolling toward the target.
  const uint32_t now = millis();
  const float dt = min(0.1f, (now - lastStep_) / 1000.0f);
  lastStep_ = now;
  scroll_ += (scrollTarget_ - scroll_) * min(1.0f, dt * 14.0f);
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
    gfx.scrollbar(theme::kWidth - 4, kAreaTop + 2, kAreaHeight - 4, contentHeight(), kAreaHeight,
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
  if (!conversation_.messages.empty()) count += 2;  // rename, delete
  return count;
}

ChatApp::MenuItem ChatApp::menuItem(uint8_t row) const {
  static const MenuItem kOrder[] = {kWrite, kCodeBlocks, kDictate, kAttach, kClearAttachments,
                                    kProvider, kModel, kNewChat, kRename, kDeleteChat};
  uint8_t visible = 0;
  for (MenuItem item : kOrder) {
    if (item == kClearAttachments && pending_.empty()) continue;
    if (item == kCodeBlocks && blocks_.empty()) continue;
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
  voice_.open([this](const PString& text) { compose(text); });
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
  const float t = ease::outCubic(ease::progress(menuOpenedAt_, 200));
  const int16_t rows = menuCount();
  const int16_t height = min<int16_t>(rows * ListView::kRowHeight + 10, theme::kContentHeight - 8);
  const int16_t top = theme::kHeight - static_cast<int16_t>(height * t) - 4;
  gfx.card(6, top, theme::kWidth - 12, height + 8, theme::kSurface, theme::kBorder, 10);
  menu_.draw(gfx, top + 5, height - 2, [this](uint16_t i, char* s, size_t n) {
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
  if (!streaming_) return;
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
