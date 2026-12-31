#include "apps/AiSettingsApp.h"

#include "ai/AiService.h"
#include "core/AppManager.h"

void AiSettingsApp::begin(AiConfig& config, AiService& ai) {
  config_ = &config;
  ai_ = &ai;
}

const char* AiSettingsApp::title() const {
  if (page_ == Page::kModels) {
    return modelsFor_ == AiProviderId::kClaude ? "Modelo do Claude" : "Modelo do Gemini";
  }
  return "Inteligência artificial";
}

void AiSettingsApp::onEnter() {
  openPage(Page::kRoot);
}

void AiSettingsApp::onResume() {
  refreshHints();
  list_.setCount(rowCount());
  invalidate();
}

bool AiSettingsApp::animating() const {
  return list_.animating() || waiting_;
}

void AiSettingsApp::refreshHints() {
  for (uint8_t i = 0; i < kAiProviderCount; ++i) {
    config_->keyHint(static_cast<AiProviderId>(i), hints_[i], sizeof(hints_[i]));
  }
}

void AiSettingsApp::openPage(Page page, AiProviderId provider) {
  page_ = page;
  modelsFor_ = provider;
  confirmClear_ = -1;
  refreshHints();
  uint16_t selected = 0;
  if (page == Page::kModels) {
    // Start on the current model when it is a preset.
    const bool claude = provider == AiProviderId::kClaude;
    const AiModelPreset* presets = claude ? AiConfig::kClaudePresets : AiConfig::kGeminiPresets;
    const uint8_t count = claude ? AiConfig::kClaudePresetCount : AiConfig::kGeminiPresetCount;
    for (uint8_t i = 0; i < count; ++i) {
      if (strcmp(presets[i].id, config_->model(provider)) == 0) selected = i;
    }
  }
  list_.reset(rowCount(), selected);
  invalidate();
}

uint16_t AiSettingsApp::rowCount() const {
  if (page_ == Page::kRoot) return kRootRows;
  const uint8_t presets = modelsFor_ == AiProviderId::kClaude ? AiConfig::kClaudePresetCount
                                                               : AiConfig::kGeminiPresetCount;
  const size_t fetched = fetchedFor_ == modelsFor_ ? fetched_.size() : 0;
  return static_cast<uint16_t>(presets + fetched + 2);
}

void AiSettingsApp::editKey(AiProviderId provider) {
  Keyboard::Options options;
  options.prompt = provider == AiProviderId::kClaude ? "Chave da Anthropic" : "Chave do Google";
  options.password = true;
  options.maxBytes = AiConfig::kKeyMax;
  options.okLabel = "Salvar";
  keyboard_.open(options, [this, provider](bool accepted, const String& text) {
    if (!accepted || text.length() == 0) return;
    switch (config_->setKey(provider, text.c_str())) {
      case AiConfig::KeyResult::kSaved:
        services_->apps->toast("Chave salva", theme::kGood);
        break;
      case AiConfig::KeyResult::kInvalid:
        services_->apps->toast("Chave inválida (20 a 220 caracteres, sem espaços)", theme::kError);
        break;
      case AiConfig::KeyResult::kStorageError:
        services_->apps->toast("Falha ao gravar na memória", theme::kError);
        break;
    }
    // Wipe the typed copy.
    memset(const_cast<char*>(text.c_str()), 0, text.length());
  });
  services_->apps->push(&keyboard_);
}

void AiSettingsApp::typeModel() {
  Keyboard::Options options;
  options.prompt = "ID do modelo";
  options.initial = String(config_->model(modelsFor_));
  options.maxBytes = 63;
  options.okLabel = "Usar";
  options.kind = Keyboard::Kind::kCode;
  const AiProviderId provider = modelsFor_;
  keyboard_.open(options, [this, provider](bool accepted, const String& text) {
    if (!accepted) return;
    String id = text;
    id.trim();
    if (id.length() == 0 || id.indexOf(' ') >= 0) {
      services_->apps->toast("ID inválido", theme::kError);
      return;
    }
    config_->setModel(provider, id.c_str());
    config_->save();
    services_->apps->toast("Modelo definido", theme::kGood);
  });
  services_->apps->push(&keyboard_);
}

void AiSettingsApp::fetchModels(AiProviderId provider, bool forTest) {
  if (ai_->busy()) {
    services_->apps->toast("A IA está ocupada; tente em instantes", theme::kWarning);
    return;
  }
  if (!ai_->startModelList(provider)) {
    services_->apps->toast(ai_->reply().error.c_str(), theme::kError, 3000);
    ai_->acknowledge();
    return;
  }
  waiting_ = true;
  waitingForTest_ = forTest;
  fetchedFor_ = provider;
  invalidate();
}

void AiSettingsApp::tick() {
  if (!waiting_ || !ai_->finished()) return;
  waiting_ = false;
  if (ai_->state() == AiService::State::kDone) {
    fetched_ = ai_->models();
    char message[64];
    snprintf(message, sizeof(message), waitingForTest_ ? "Chave válida · %u modelos" : "%u modelos encontrados",
             static_cast<unsigned>(fetched_.size()));
    services_->apps->toast(message, theme::kGood, 2500);
  } else {
    services_->apps->toast(ai_->reply().error.c_str(), theme::kError, 3500);
  }
  ai_->acknowledge();
  list_.setCount(rowCount());
  invalidate();
}

ListRow AiSettingsApp::row(uint16_t index, char* s, size_t n) {
  ListRow r;
  AiPreferences& prefs = config_->prefs();
  if (page_ == Page::kRoot) {
    switch (index) {
      case kProviderRow:
        r.title = "Provedor do chat";
        r.hasIcon = true;
        r.icon = Icon::kAi;
        snprintf(s, n, "%s", AiConfig::providerName(prefs.provider));
        r.detailColor = theme::kAccent;
        break;
      case kClaudeKeyRow:
      case kGeminiKeyRow: {
        const uint8_t which = index == kClaudeKeyRow ? 0 : 1;
        r.title = which == 0 ? "Chave da Anthropic" : "Chave do Google";
        r.hasIcon = true;
        r.icon = Icon::kKey;
        if (confirmClear_ == static_cast<int16_t>(index)) {
          snprintf(s, n, "pressione para apagar");
          r.detailColor = theme::kError;
        } else {
          snprintf(s, n, "%s", hints_[which]);
          r.detailColor = config_->hasKey(static_cast<AiProviderId>(which)) ? theme::kGood : theme::kWarning;
        }
        break;
      }
      case kClaudeModelRow:
        r.title = "Modelo do Claude";
        r.hasIcon = true;
        r.icon = Icon::kModel;
        r.chevron = true;
        snprintf(s, n, "%s", AiConfig::modelLabel(prefs.claudeModel));
        break;
      case kGeminiModelRow:
        r.title = "Modelo do Gemini";
        r.hasIcon = true;
        r.icon = Icon::kModel;
        r.chevron = true;
        snprintf(s, n, "%s", AiConfig::modelLabel(prefs.geminiModel));
        break;
      case kEffortRow:
        r.title = "Esforço (Claude)";
        r.hasIcon = true;
        r.icon = Icon::kGauge;
        snprintf(s, n, "%s", AiConfig::effortLabel(prefs.effort));
        break;
      case kMaxTokensRow:
        r.title = "Tamanho máximo";
        r.hasIcon = true;
        r.icon = Icon::kSliders;
        snprintf(s, n, "%u tokens", prefs.maxTokens);
        break;
      case kStyleRow:
        r.title = "Estilo das respostas";
        r.hasIcon = true;
        r.icon = Icon::kPencil;
        snprintf(s, n, "%s", prefs.style == 1 ? "detalhado" : "conciso");
        break;
      case kFallbackRow:
        r.title = "Fallback em recusas";
        r.hasIcon = true;
        r.icon = Icon::kRefresh;
        snprintf(s, n, "%s", prefs.fallback ? "sim" : "não");
        break;
      case kActionsRow:
        r.title = "Agir no aparelho";
        r.hasIcon = true;
        r.icon = Icon::kStar;
        snprintf(s, n, "%s", prefs.actions ? "sim" : "não, só conversar");
        break;
      case kWebRow:
        r.title = "Pesquisar na web";
        r.hasIcon = true;
        r.icon = Icon::kGlobe;
        snprintf(s, n, "%s", prefs.actions && prefs.webSearch ? "sim (cobrado à parte)" : "não");
        break;
      case kVoiceRow:
        r.title = "Voz da IA";
        r.hasIcon = true;
        r.icon = Icon::kVoice;
        snprintf(s, n, "%s · %s", config_->voice().id, config_->voice().label);
        break;
      case kSpeakRow:
        r.title = "Ler resposta do ditado";
        r.hasIcon = true;
        r.icon = Icon::kSpeaker;
        snprintf(s, n, "%s", prefs.speakDictated ? "em voz alta" : "não");
        break;
      case kTestRow:
        r.title = "Testar chave";
        r.hasIcon = true;
        r.icon = Icon::kCheck;
        if (waiting_ && waitingForTest_) {
          snprintf(s, n, "testando…");
        } else {
          snprintf(s, n, "%s", AiConfig::providerName(prefs.provider));
        }
        break;
      case kPrivacyRow:
        r.title = "Onde ficam as chaves";
        r.hasIcon = true;
        r.icon = Icon::kInfo;
        snprintf(s, n, "NVS, sem criptografia");
        r.titleColor = theme::kTextMuted;
        r.detailColor = theme::kTextFaint;
        break;
    }
  } else {
    const bool claude = modelsFor_ == AiProviderId::kClaude;
    const AiModelPreset* presets = claude ? AiConfig::kClaudePresets : AiConfig::kGeminiPresets;
    const uint8_t presetCount = claude ? AiConfig::kClaudePresetCount : AiConfig::kGeminiPresetCount;
    const size_t fetched = fetchedFor_ == modelsFor_ ? fetched_.size() : 0;
    const char* current = config_->model(modelsFor_);
    r.hasIcon = true;
    r.icon = Icon::kModel;
    if (index < presetCount) {
      r.title = presets[index].label;
      const bool active = strcmp(presets[index].id, current) == 0;
      snprintf(s, n, "%s", active ? "✓ em uso" : presets[index].id);
      r.detailColor = active ? theme::kGood : theme::kTextFaint;
    } else if (index < presetCount + fetched) {
      const AiModelInfo& info = fetched_[index - presetCount];
      r.title = info.label.empty() ? info.id.c_str() : info.label.c_str();
      const bool active = info.id == current;
      snprintf(s, n, "%s", active ? "✓ em uso" : info.id.c_str());
      r.detailColor = active ? theme::kGood : theme::kTextFaint;
    } else if (index == presetCount + fetched) {
      r.title = "Buscar modelos da conta";
      r.hasIcon = true;
      r.icon = Icon::kRefresh;
      if (waiting_ && !waitingForTest_) snprintf(s, n, "buscando…");
    } else {
      r.title = "Digitar ID do modelo";
      r.hasIcon = true;
      r.icon = Icon::kKeyboard;
    }
  }
  r.detail = s[0] != '\0' ? s : nullptr;
  return r;
}

void AiSettingsApp::activate(uint16_t index) {
  AiPreferences& prefs = config_->prefs();
  if (page_ == Page::kModels) {
    const bool claude = modelsFor_ == AiProviderId::kClaude;
    const AiModelPreset* presets = claude ? AiConfig::kClaudePresets : AiConfig::kGeminiPresets;
    const uint8_t presetCount = claude ? AiConfig::kClaudePresetCount : AiConfig::kGeminiPresetCount;
    const size_t fetched = fetchedFor_ == modelsFor_ ? fetched_.size() : 0;
    if (index < presetCount) {
      config_->setModel(modelsFor_, presets[index].id);
    } else if (index < presetCount + fetched) {
      config_->setModel(modelsFor_, fetched_[index - presetCount].id.c_str());
    } else if (index == presetCount + fetched) {
      fetchModels(modelsFor_, false);
      return;
    } else {
      typeModel();
      return;
    }
    config_->save();
    services_->apps->toast("Modelo definido", theme::kGood);
    invalidate();
    return;
  }

  switch (index) {
    case kProviderRow:
      prefs.provider = prefs.provider == AiProviderId::kClaude ? AiProviderId::kGemini : AiProviderId::kClaude;
      break;
    case kClaudeKeyRow:
    case kGeminiKeyRow: {
      const AiProviderId provider = index == kClaudeKeyRow ? AiProviderId::kClaude : AiProviderId::kGemini;
      if (confirmClear_ == static_cast<int16_t>(index)) {
        config_->clearKey(provider);
        confirmClear_ = -1;
        refreshHints();
        services_->apps->toast("Chave apagada");
        invalidate();
        return;
      }
      editKey(provider);
      return;
    }
    case kClaudeModelRow:
      openPage(Page::kModels, AiProviderId::kClaude);
      return;
    case kGeminiModelRow:
      openPage(Page::kModels, AiProviderId::kGemini);
      return;
    case kEffortRow:
      prefs.effort = (prefs.effort + 1) % 3;
      break;
    case kMaxTokensRow: {
      uint8_t current = 0;
      while (current < AiConfig::kMaxTokenOptionCount && AiConfig::kMaxTokenOptions[current] != prefs.maxTokens) {
        ++current;
      }
      prefs.maxTokens = AiConfig::kMaxTokenOptions[(current + 1) % AiConfig::kMaxTokenOptionCount];
      break;
    }
    case kStyleRow:
      prefs.style = prefs.style == 1 ? 0 : 1;
      break;
    case kFallbackRow:
      prefs.fallback = !prefs.fallback;
      break;
    case kActionsRow:
      prefs.actions = !prefs.actions;
      break;
    case kWebRow:
      if (!prefs.actions) {
        services_->apps->toast("Ligue antes “Agir no aparelho”", theme::kWarning);
        return;
      }
      prefs.webSearch = !prefs.webSearch;
      break;
    case kVoiceRow:
      config_->nextVoice(1);
      break;
    case kSpeakRow:
      prefs.speakDictated = !prefs.speakDictated;
      break;
    case kTestRow:
      fetchModels(prefs.provider, true);
      return;
    default:
      return;
  }
  config_->save();
  invalidate();
}

bool AiSettingsApp::handle(const InputEvent& event) {
  if (list_.handle(event)) {
    confirmClear_ = -1;
    invalidate();
    return true;
  }
  switch (event.type) {
    case InputEventType::kPrimaryClick:
      activate(list_.selected());
      return true;
    case InputEventType::kPrimaryLongPress:
      if (page_ == Page::kRoot &&
          (list_.selected() == kClaudeKeyRow || list_.selected() == kGeminiKeyRow)) {
        confirmClear_ = static_cast<int16_t>(list_.selected());
        invalidate();
      }
      return true;
    case InputEventType::kBackClick:
      if (page_ == Page::kModels) {
        const uint16_t back = modelsFor_ == AiProviderId::kClaude ? kClaudeModelRow : kGeminiModelRow;
        openPage(Page::kRoot);
        list_.select(back, false);
        return true;
      }
      return false;
    default:
      return false;
  }
}

void AiSettingsApp::draw(Gfx& gfx) {
  Canvas& c = gfx.canvas();
  c.fillRect(0, theme::kContentTop, theme::kWidth, theme::kContentHeight, theme::kBackground);
  list_.draw(gfx, theme::kContentTop + 2, theme::kContentHeight - 2,
             [this](uint16_t i, char* s, size_t n) { return row(i, s, n); });
}
