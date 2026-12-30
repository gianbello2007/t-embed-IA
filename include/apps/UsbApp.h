#pragma once

#include "apps/CdcSendApp.h"
#include "apps/HidTypeApp.h"
#include "core/App.h"
#include "ui/FilePicker.h"
#include "ui/Keyboard.h"
#include "ui/ListView.h"
#include "ui/Sheet.h"
#include "usb/UsbService.h"

// USB: keyboard and file transfer to the computer.
//
// Shows the mode (console or USB), the link, the receiver and Caps Lock, and
// holds the keyboard options (layout, speed, line breaks, tabs, indentation).
// Other apps reach the same screens through typeText(), typeFile() and
// sendFile(); nothing is typed or sent without the confirmation screens.
class UsbApp : public App {
 public:
  void begin(UsbService& usb);

  // Opens the typing preview for `text` (nothing is typed yet).
  void typeText(const char* text, size_t length, const char* source);
  // Same for a text file on the MicroSD (up to 64 KB).  False with a toast
  // when the file cannot be typed.
  bool typeFile(const char* path);
  // Opens the send screen for a MicroSD file.
  void sendFile(const char* path);

  const char* name() const override { return "USB"; }
  const char* summary() const override { return "Teclado e arquivos no computador"; }
  const char* title() const override;
  Icon icon() const override { return Icon::kUsb; }
  void onEnter() override;
  void onResume() override;
  void onExit() override;
  bool handle(const InputEvent& event) override;
  void tick() override;
  void draw(Gfx& gfx) override;
  bool animating() const override;

  static constexpr size_t kMaxTypeBytes = 64 * 1024;

 private:
  enum class Page : uint8_t { kMain, kReceiver };
  enum Row : uint8_t {
    kActivate,
    kTypeText,
    kTypeFile,
    kKeys,
    kSendFile,
    kLayout,
    kSpeed,
    kNewline,
    kTabs,
    kIndent,
    kReceiver,
    kConsole,
  };
  enum Action : int { kConfirmConsole = 1, kLayoutBase = 100, kKeyBase = 200 };

  void rebuild();
  ListRow row(uint16_t index, char* scratch, size_t size);
  void activateRow(Row row);
  void openKeys();
  void drawHeader(Gfx& gfx);
  void drawReceiver(Gfx& gfx);

  UsbService* usb_{nullptr};
  Page page_{Page::kMain};
  Row rows_[12]{};
  uint8_t rowCount_{0};
  ListView list_;
  Sheet sheet_;
  Keyboard keyboard_;
  FilePicker picker_;
  HidTypeApp typeApp_;
  CdcSendApp sendApp_;
  bool prefsChanged_{false};
  bool lastActive_{false};
  bool lastMounted_{false};
  bool lastReceiver_{false};
  bool lastCaps_{false};
};
