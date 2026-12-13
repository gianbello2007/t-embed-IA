#pragma once

#include "core/App.h"
#include "core/Psram.h"
#include "ui/Sheet.h"
#include "usb/UsbService.h"

// Sends one MicroSD file to the computer over the USB data port.  The
// receiver program (tools/tembed_receiver.py) must be running there: it
// accepts the offer, saves the file in the folder it was given and confirms
// every block and the final CRC.
//
//   press: activate USB / close when finished · button: cancel and close
class CdcSendApp : public App {
 public:
  void begin(UsbService& usb) { usb_ = &usb; }
  // Configure before pushing.
  void open(const char* path, uint32_t size);

  const char* name() const override { return "Enviar ao computador"; }
  Icon icon() const override { return Icon::kSend; }
  void onEnter() override;
  void onExit() override;
  bool handle(const InputEvent& event) override;
  void tick() override;
  void draw(Gfx& gfx) override;
  bool animating() const override;
  bool keepAwake() const override { return started_ && !finished(); }

 private:
  enum Action : int { kActivate = 1, kStart, kCancel };

  void start();
  bool finished() const;

  UsbService* usb_{nullptr};
  PString path_;
  uint32_t size_{0};
  bool started_{false};
  UsbService::SendStatus status_{};
  uint32_t speedAt_{0};
  uint32_t speedBytes_{0};
  float rate_{0};  // bytes per second, smoothed
  Sheet sheet_;
};
