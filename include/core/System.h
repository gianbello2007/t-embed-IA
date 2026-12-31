#pragma once

#include <freertos/FreeRTOS.h>
#include <freertos/queue.h>

#include "agent/Signals.h"
#include "agent/Toolbox.h"
#include "ai/AiConfig.h"
#include "ai/AiService.h"
#include "ai/Conversation.h"
#include "apps/AiSettingsApp.h"
#include "apps/AlertApp.h"
#include "apps/ChatApp.h"
#include "apps/EditorApp.h"
#include "apps/FilesApp.h"
#include "apps/HardwareLabApp.h"
#include "apps/HomeApp.h"
#include "apps/PcVoiceApp.h"
#include "apps/PhoneApp.h"
#include "apps/RemindersApp.h"
#include "apps/ScriptsApp.h"
#include "apps/SettingsApp.h"
#include "apps/SystemApp.h"
#include "apps/TalkApp.h"
#include "apps/TerminalApp.h"
#include "apps/UsbApp.h"
#include "core/AppManager.h"
#include "core/Clipboard.h"
#include "core/HealthMonitor.h"
#include "core/PowerManager.h"
#include "core/PsramBox.h"
#include "core/Services.h"
#include "hardware/Battery.h"
#include "hardware/Board.h"
#include "hardware/Cc1101.h"
#include "hardware/Diagnostics.h"
#include "hardware/Display.h"
#include "hardware/Input.h"
#include "hardware/IrTransceiver.h"
#include "hardware/Microphone.h"
#include "hardware/Nrf24.h"
#include "hardware/Pn532.h"
#include "hardware/Rgb.h"
#include "hardware/SdBench.h"
#include "hardware/Speaker.h"
#include "hardware/SpiBus.h"
#include "hardware/Storage.h"
#include "phone/PhoneService.h"
#include "script/ScriptRunner.h"
#include "services/FileOps.h"
#include "services/ReminderService.h"
#include "services/SerialConsole.h"
#include "services/Settings.h"
#include "services/TimeService.h"
#include "services/WiFiService.h"
#include "ui/Gfx.h"
#include "usb/UsbService.h"

class System {
 public:
  void begin();
  void tick();

 private:
  QueueHandle_t events_{nullptr};
  Board board_;
  HealthMonitor health_;
  PowerManager power_;
  SpiBus spiBus_;
  Display display_;
  Input input_;
  Rgb rgb_;
  Storage storage_;
  Diagnostics diagnostics_;
  Battery battery_;
  WiFiService wifi_;
  Settings settings_;
  TimeService clock_;
  AiConfig aiConfig_;
  AiService ai_;
  ConversationStore chats_;
  Microphone mic_;
  Speaker speaker_;
  IrTransceiver ir_;
  Pn532 nfc_;
  Cc1101 cc1101_;
  Nrf24 nrf24_;
  SdBench sdBench_;
  FileOps files_;
  Clipboard clipboard_;
  SerialConsole console_;
  UsbService usb_;
  ScriptRunner scripts_;
  ReminderService reminders_;
  phone::PhoneService phone_;
  agent::Signals signals_;
  Gfx gfx_;
  AppManager apps_;
  Services services_;

  // Apps in PSRAM (core/PsramBox.h), created at the start of begin().
  bool createApps();
  // Marks a boot step (RTC record, serial) and shows it on the boot screen.
  void step(const char* name);
  HomeApp home_;
  PsramBox<ChatApp> chatApp_;
  PsramBox<FilesApp> filesApp_;
  PsramBox<EditorApp> editorApp_;
  PsramBox<TerminalApp> terminalApp_;
  PsramBox<UsbApp> usbApp_;
  PsramBox<ScriptsApp> scriptsApp_;
  PsramBox<SettingsApp> settingsApp_;
  PsramBox<AiSettingsApp> aiSettingsApp_;
  PsramBox<SystemApp> systemApp_;
  PsramBox<HardwareLabApp> labApp_;
  PsramBox<PcVoiceApp> pcVoiceApp_;
  PsramBox<PhoneApp> phoneApp_;
  PsramBox<TalkApp> talkApp_;
  PsramBox<RemindersApp> remindersApp_;
  PsramBox<AlertApp> alertApp_;
  PsramBox<agent::Toolbox> toolbox_;
};
