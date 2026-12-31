#include "ai/AiConfig.h"

#include <Preferences.h>

namespace {
constexpr const char* kPrefsNamespace = "tembed-ai";
constexpr const char* kKeysNamespace = "tembed-keys";

const char* keyName(AiProviderId provider) {
  return provider == AiProviderId::kClaude ? "claude" : "gemini";
}

void copyModel(char* out, size_t size, const char* id) {
  strncpy(out, id, size - 1);
  out[size - 1] = '\0';
}
}  // namespace

// Defaults follow each provider's current documentation (December 2026).
// The model list can also be fetched from the account in Settings → IA.
const AiModelPreset AiConfig::kClaudePresets[] = {
    {"claude-opus-5-5", "Opus 5.5"},
    {"claude-sonnet-5-5", "Sonnet 5.5"},
    {"claude-haiku-5-5", "Haiku 5.5"},
};
const uint8_t AiConfig::kClaudePresetCount = sizeof(kClaudePresets) / sizeof(kClaudePresets[0]);

const AiModelPreset AiConfig::kGeminiPresets[] = {
    {"gemini-3.6-flash", "Gemini 3.6 Flash"},
    {"gemini-3.8-flash", "Gemini 3.8 Flash"},
    {"gemini-3.5-flash-lite", "Gemini 3.5 Flash-Lite"},
};
const uint8_t AiConfig::kGeminiPresetCount = sizeof(kGeminiPresets) / sizeof(kGeminiPresets[0]);

// A few of the 30 voices, as different from each other as possible.
const AiVoice AiConfig::kVoices[] = {
    {"Puck", "animada"},     {"Kore", "firme"},        {"Sulafat", "calorosa"}, {"Charon", "informativa"},
    {"Aoede", "leve"},       {"Achird", "amigável"},   {"Leda", "jovem"},       {"Fenrir", "empolgada"},
};
const uint8_t AiConfig::kVoiceCount = sizeof(kVoices) / sizeof(kVoices[0]);

void AiConfig::nextVoice(int step) {
  prefs_.voice = static_cast<uint8_t>((prefs_.voice + kVoiceCount + step % kVoiceCount) % kVoiceCount);
}

const uint16_t AiConfig::kMaxTokenOptions[] = {2048, 4096, 8192, 16384};
const uint8_t AiConfig::kMaxTokenOptionCount = sizeof(kMaxTokenOptions) / sizeof(kMaxTokenOptions[0]);

void AiConfig::begin() {
  copyModel(prefs_.claudeModel, sizeof(prefs_.claudeModel), kClaudePresets[0].id);
  copyModel(prefs_.geminiModel, sizeof(prefs_.geminiModel), kGeminiPresets[0].id);

  Preferences prefs;
  if (prefs.begin(kPrefsNamespace, true)) {
    const uint8_t provider = prefs.getUChar("provider", 0);
    prefs_.provider = provider == 1 ? AiProviderId::kGemini : AiProviderId::kClaude;
    String model = prefs.getString("cmodel", "");
    if (model.length() > 0) copyModel(prefs_.claudeModel, sizeof(prefs_.claudeModel), model.c_str());
    model = prefs.getString("gmodel", "");
    if (model.length() > 0) copyModel(prefs_.geminiModel, sizeof(prefs_.geminiModel), model.c_str());
    prefs_.effort = min<uint8_t>(2, prefs.getUChar("effort", prefs_.effort));
    prefs_.maxTokens = prefs.getUShort("maxtok", prefs_.maxTokens);
    if (prefs_.maxTokens < 1024) prefs_.maxTokens = 8192;
    prefs_.style = min<uint8_t>(1, prefs.getUChar("style", prefs_.style));
    prefs_.fallback = prefs.getBool("fallback", prefs_.fallback);
    prefs_.voice = prefs.getUChar("voice", prefs_.voice);
    if (prefs_.voice >= kVoiceCount) prefs_.voice = 0;
    prefs_.volume = min<uint8_t>(100, prefs.getUChar("volume", prefs_.volume));
    prefs_.speakDictated = prefs.getBool("speak", prefs_.speakDictated);
    prefs_.actions = prefs.getBool("actions", prefs_.actions);
    prefs_.webSearch = prefs.getBool("websearch", prefs_.webSearch);
    prefs.end();
  }

  if (prefs.begin(kKeysNamespace, true)) {
    for (uint8_t i = 0; i < kAiProviderCount; ++i) {
      hasKey_[i] = prefs.isKey(keyName(static_cast<AiProviderId>(i)));
    }
    prefs.end();
  }
}

bool AiConfig::save() {
  Preferences prefs;
  if (!prefs.begin(kPrefsNamespace, false)) return false;
  prefs.putUChar("provider", static_cast<uint8_t>(prefs_.provider));
  prefs.putString("cmodel", prefs_.claudeModel);
  prefs.putString("gmodel", prefs_.geminiModel);
  prefs.putUChar("effort", prefs_.effort);
  prefs.putUShort("maxtok", prefs_.maxTokens);
  prefs.putUChar("style", prefs_.style);
  prefs.putBool("fallback", prefs_.fallback);
  prefs.putUChar("voice", prefs_.voice);
  prefs.putUChar("volume", prefs_.volume);
  prefs.putBool("speak", prefs_.speakDictated);
  prefs.putBool("actions", prefs_.actions);
  prefs.putBool("websearch", prefs_.webSearch);
  prefs.end();
  return true;
}

const char* AiConfig::model(AiProviderId provider) const {
  return provider == AiProviderId::kClaude ? prefs_.claudeModel : prefs_.geminiModel;
}

void AiConfig::setModel(AiProviderId provider, const char* id) {
  if (id == nullptr || id[0] == '\0') return;
  if (provider == AiProviderId::kClaude) {
    copyModel(prefs_.claudeModel, sizeof(prefs_.claudeModel), id);
  } else {
    copyModel(prefs_.geminiModel, sizeof(prefs_.geminiModel), id);
  }
}

bool AiConfig::hasKey(AiProviderId provider) const {
  return hasKey_[static_cast<uint8_t>(provider)];
}

bool AiConfig::readKey(AiProviderId provider, char* out, size_t size) const {
  out[0] = '\0';
  if (!hasKey(provider)) return false;
  Preferences prefs;
  if (!prefs.begin(kKeysNamespace, true)) return false;
  const size_t length = prefs.getString(keyName(provider), out, size);
  prefs.end();
  return length > 0 && out[0] != '\0';
}

AiConfig::KeyResult AiConfig::setKey(AiProviderId provider, const char* key) {
  const size_t length = strlen(key);
  if (length < 20 || length > kKeyMax) return KeyResult::kInvalid;
  for (size_t i = 0; i < length; ++i) {
    const char c = key[i];
    if (c <= ' ' || c > '~') return KeyResult::kInvalid;  // printable ASCII, no spaces
  }
  Preferences prefs;
  if (!prefs.begin(kKeysNamespace, false)) return KeyResult::kStorageError;
  const size_t written = prefs.putString(keyName(provider), key);
  prefs.end();
  if (written != length) return KeyResult::kStorageError;
  hasKey_[static_cast<uint8_t>(provider)] = true;
  return KeyResult::kSaved;
}

bool AiConfig::clearKey(AiProviderId provider) {
  Preferences prefs;
  if (!prefs.begin(kKeysNamespace, false)) return false;
  prefs.remove(keyName(provider));
  prefs.end();
  hasKey_[static_cast<uint8_t>(provider)] = false;
  return true;
}

void AiConfig::keyHint(AiProviderId provider, char* out, size_t size) const {
  char key[kKeyMax + 1];
  if (!readKey(provider, key, sizeof(key))) {
    snprintf(out, size, "não configurada");
    return;
  }
  const size_t length = strlen(key);
  snprintf(out, size, "…%s", key + (length > 4 ? length - 4 : 0));
  memset(key, 0, sizeof(key));
}

const char* AiConfig::providerName(AiProviderId provider) {
  return provider == AiProviderId::kClaude ? "Claude" : "Gemini";
}

const char* AiConfig::providerSlug(AiProviderId provider) {
  return keyName(provider);
}

bool AiConfig::parseProvider(const char* text, AiProviderId& out) {
  if (strcasecmp(text, "claude") == 0 || strcasecmp(text, "anthropic") == 0) {
    out = AiProviderId::kClaude;
    return true;
  }
  if (strcasecmp(text, "gemini") == 0 || strcasecmp(text, "google") == 0) {
    out = AiProviderId::kGemini;
    return true;
  }
  return false;
}

const char* AiConfig::modelLabel(const char* id) {
  for (uint8_t i = 0; i < kClaudePresetCount; ++i) {
    if (strcmp(id, kClaudePresets[i].id) == 0) return kClaudePresets[i].label;
  }
  for (uint8_t i = 0; i < kGeminiPresetCount; ++i) {
    if (strcmp(id, kGeminiPresets[i].id) == 0) return kGeminiPresets[i].label;
  }
  return id;
}

const char* AiConfig::effortLabel(uint8_t effort) {
  switch (effort) {
    case 0:
      return "rápido";
    case 2:
      return "profundo";
    default:
      return "equilibrado";
  }
}

const char* AiConfig::effortValue(uint8_t effort) {
  switch (effort) {
    case 0:
      return "low";
    case 2:
      return "high";
    default:
      return "medium";
  }
}
