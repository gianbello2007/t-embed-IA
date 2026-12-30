#pragma once

#include "core/App.h"
#include "ui/Keyboard.h"
#include "ui/ListView.h"

class AiSettingsPage;

// Settings: Wi-Fi, display, encoder, time, LEDs and about.  Pages are
// in-app (no extra stack entries) so "back" walks up the page tree.
class SettingsApp : public App {
 public:
  const char* name() const override { return "Configurações"; }
  const char* summary() const override { return "Wi-Fi, IA, tela e muito mais"; }
  const char* title() const override;
  Icon icon() const override { return Icon::kSettings; }
  void onEnter() override;
  void onResume() override;
  bool handle(const InputEvent& event) override;
  void tick() override;
  void draw(Gfx& gfx) override;
  bool animating() const override;

  // Before pushing: open straight on the Wi-Fi page (terminal "wifi").
  void openWifiNext() { startOnWifi_ = true; }

  // Extension point for pages owned by other modules (the AI settings page).
  void setAiPage(App* page) { aiPage_ = page; }

 private:
  enum class Page : uint8_t { kRoot, kWifi, kSaved, kWifiDiag, kDisplay, kInput, kTime, kLeds, kAbout };
  // Rows of the Wi-Fi diagnostic page, in display order.
  enum class DiagRow : uint8_t {
    kState, kAdvice0, kAdvice1, kAdvice2, kSaved, kScan, kDriver, kFailure, kCodes, kMemory, kRetry
  };
  static constexpr uint8_t kDiagRowMax = 11;

  void open(Page page);
  uint16_t rowCount() const;
  ListRow row(uint16_t index, char* scratch, size_t size);
  void activate(uint16_t index);
  bool adjust(uint16_t index, int8_t direction);  // value editing with the encoder
  void applyDisplay();
  void applyInput();
  void connectTo(uint8_t scanIndex);
  void editName();
  uint8_t diagRows(DiagRow* out) const;
  ListRow diagRow(uint16_t index, char* s, size_t n);

  Page page_{Page::kRoot};
  ListView list_;
  bool editing_{false};
  int16_t confirmForget_{-1};
  Keyboard keyboard_;
  App* aiPage_{nullptr};
  uint32_t scanSeenAt_{0};
  uint32_t diagDrawnAt_{0};
  bool startOnWifi_{false};
};
