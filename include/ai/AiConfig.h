#pragma once

#include <Arduino.h>

enum class AiProviderId : uint8_t { kClaude = 0, kGemini = 1 };
constexpr uint8_t kAiProviderCount = 2;

struct AiModelPreset {
  const char* id;
  const char* label;
};

// AI preferences (NVS namespace "tembed-ai") and API keys (namespace
// "tembed-keys").  Keys are read from NVS only when a request is built and
// are never printed; the UI shows at most their last four characters.
// NVS is not encrypted on this firmware: anyone with physical access to the
// flash can read the keys (documented in docs/API_INTEGRATION.md).
struct AiVoice {
  const char* id;     // Gemini's name
  const char* label;  // what it sounds like, as Google describes it
};

struct AiPreferences {
  AiProviderId provider{AiProviderId::kClaude};
  char claudeModel[64]{};
  char geminiModel[64]{};
  uint8_t effort{1};          // Claude output_config.effort: 0 low, 1 medium, 2 high
  uint16_t maxTokens{8192};   // response budget (includes thinking)
  uint8_t style{0};           // 0 concise, 1 detailed
  bool fallback{true};        // Claude server-side fallback on refusals
  uint8_t voice{0};           // index into AiConfig::kVoices
  uint8_t volume{80};         // speech, 0..100
  bool speakDictated{true};   // read aloud the replies to dictated messages
  bool actions{true};         // the chat may use the functions of the board
  bool webSearch{true};       // and search the web (charged by the provider)
};

class AiConfig {
 public:
  static constexpr size_t kKeyMax = 220;
  static const AiModelPreset kClaudePresets[];
  static const uint8_t kClaudePresetCount;
  static const AiModelPreset kGeminiPresets[];
  static const uint8_t kGeminiPresetCount;
  static const AiVoice kVoices[];
  static const uint8_t kVoiceCount;
  static const uint16_t kMaxTokenOptions[];
  static const uint8_t kMaxTokenOptionCount;

  void begin();
  AiPreferences& prefs() { return prefs_; }
  const AiPreferences& prefs() const { return prefs_; }
  bool save();

  const AiVoice& voice() const { return kVoices[prefs_.voice]; }
  void nextVoice(int step);  // does not save

  const char* model(AiProviderId provider) const;
  void setModel(AiProviderId provider, const char* id);

  bool hasKey(AiProviderId provider) const;
  // Copies the key into `out` (NUL-terminated).  Wipe `out` after use.
  bool readKey(AiProviderId provider, char* out, size_t size) const;
  enum class KeyResult : uint8_t { kSaved, kInvalid, kStorageError };
  KeyResult setKey(AiProviderId provider, const char* key);
  bool clearKey(AiProviderId provider);
  // "…a1B2" or "não configurada".
  void keyHint(AiProviderId provider, char* out, size_t size) const;

  static const char* providerName(AiProviderId provider);
  static const char* providerSlug(AiProviderId provider);  // "claude" / "gemini"
  static bool parseProvider(const char* text, AiProviderId& out);
  // Short label for a model id: preset label, or the id itself.
  static const char* modelLabel(const char* id);
  static const char* effortLabel(uint8_t effort);
  static const char* effortValue(uint8_t effort);  // "low" / "medium" / "high"

 private:
  AiPreferences prefs_{};
  bool hasKey_[kAiProviderCount]{};
};
