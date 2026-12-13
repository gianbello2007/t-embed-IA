#pragma once

#include <freertos/FreeRTOS.h>
#include <freertos/queue.h>

#include "ai/AiConfig.h"
#include "ai/AiService.h"
#include "ai/Conversation.h"
#include "apps/AiSettingsApp.h"
#include "apps/ChatApp.h"
#include "apps/EditorApp.h"
#include "apps/FilesApp.h"
#include "apps/HardwareLabApp.h"
#include "apps/HomeApp.h"
#include "apps/ScriptsApp.h"
#include "apps/SettingsApp.h"
#include "apps/SystemApp.h"
#include "apps/TerminalApp.h"
#include "apps/UsbApp.h"
#include "core/AppManager.h"
#include "core/Clipboard.h"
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
#include "script/ScriptRunner.h"
#include "services/FileOps.h"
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
  Gfx gfx_;
  AppManager apps_;
  Services services_;

  HomeApp home_;
  ChatApp chatApp_;
  FilesApp filesApp_;
  EditorApp editorApp_;
  TerminalApp terminalApp_;
  UsbApp usbApp_;
  ScriptsApp scriptsApp_;
  SettingsApp settingsApp_;
  AiSettingsApp aiSettingsApp_;
  SystemApp systemApp_;
  HardwareLabApp labApp_;
};
