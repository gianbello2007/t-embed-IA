#pragma once

#include "ai/AiConfig.h"
#include "ai/AiProvider.h"
#include "core/App.h"
#include "core/Psram.h"
#include "ui/Keyboard.h"
#include "ui/ListView.h"

class AiService;

// Settings → Inteligência artificial: provider, API keys (typed on the
// device, masked), models (presets, list fetched from the account or a typed
// id), effort, response size, style and the refusal fallback.
class AiSettingsApp : public App {
 public:
  void begin(AiConfig& config, AiService& ai);

  const char* name() const override { return "Inteligência artificial"; }
  const char* title() const override;
  Icon icon() const override { return Icon::kAi; }
  void onEnter() override;
  void onResume() override;
  bool handle(const InputEvent& event) override;
  void tick() override;
  void draw(Gfx& gfx) override;
  bool animating() const override;

 private:
  enum class Page : uint8_t { kRoot, kModels };
  enum Row : uint8_t {
    kProviderRow,
    kClaudeKeyRow,
    kGeminiKeyRow,
    kClaudeModelRow,
    kGeminiModelRow,
    kEffortRow,
    kMaxTokensRow,
    kStyleRow,
    kFallbackRow,
    kActionsRow,
    kWebRow,
    kVoiceRow,
    kSpeakRow,
    kTestRow,
    kPrivacyRow,
    kRootRows,
  };

  void openPage(Page page, AiProviderId provider = AiProviderId::kClaude);
  void refreshHints();
  void editKey(AiProviderId provider);
  void typeModel();
  void fetchModels(AiProviderId provider, bool forTest);
  uint16_t rowCount() const;
  ListRow row(uint16_t index, char* scratch, size_t size);
  void activate(uint16_t index);

  AiConfig* config_{nullptr};
  AiService* ai_{nullptr};
  Page page_{Page::kRoot};
  AiProviderId modelsFor_{AiProviderId::kClaude};
  ListView list_;
  Keyboard keyboard_;
  char hints_[kAiProviderCount][24]{};
  int16_t confirmClear_{-1};
  bool waiting_{false};
  bool waitingForTest_{false};
  PVector<AiModelInfo> fetched_;
  AiProviderId fetchedFor_{AiProviderId::kClaude};
};
