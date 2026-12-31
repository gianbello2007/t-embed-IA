#pragma once

namespace agent {
class Signals;
class Toolbox;
}  // namespace agent

namespace phone {
class PhoneService;
}  // namespace phone

class AiConfig;
class App;
class AiService;
class AppManager;
class ChatApp;
struct Clipboard;
class ConversationStore;
class EditorApp;
class FileOps;
class FilesApp;
class Microphone;
class Battery;
class Cc1101;
class IrTransceiver;
class Nrf24;
class Pn532;
class SdBench;
class Speaker;
class Diagnostics;
class Display;
class Gfx;
class HealthMonitor;
class PowerManager;
class Input;
class ReminderService;
class Rgb;
class ScriptRunner;
class ScriptsApp;
class Settings;
class SettingsApp;
class TerminalApp;
class SpiBus;
class Storage;
class TimeService;
class UsbApp;
class UsbService;
class WiFiService;

// Everything an app may use.  Apps never touch GPIO or buses directly.
struct Services {
  AppManager* apps{nullptr};
  Gfx* gfx{nullptr};
  Display* display{nullptr};
  Input* input{nullptr};
  Rgb* rgb{nullptr};
  SpiBus* spi{nullptr};
  Storage* storage{nullptr};
  Diagnostics* diagnostics{nullptr};
  Battery* battery{nullptr};
  WiFiService* wifi{nullptr};
  Settings* settings{nullptr};
  TimeService* clock{nullptr};
  AiConfig* aiConfig{nullptr};
  AiService* ai{nullptr};
  ConversationStore* chats{nullptr};
  Microphone* mic{nullptr};
  FileOps* files{nullptr};
  Clipboard* clipboard{nullptr};
  UsbService* usb{nullptr};
  phone::PhoneService* phone{nullptr};
  ScriptRunner* scripts{nullptr};
  HealthMonitor* health{nullptr};
  PowerManager* power{nullptr};
  // The AI as an agent (docs/AGENT.md).
  ReminderService* reminders{nullptr};
  agent::Signals* signals{nullptr};
  agent::Toolbox* toolbox{nullptr};
  // Hardware Lab drivers (used by the Lab screens and the agent).
  Speaker* speaker{nullptr};
  IrTransceiver* ir{nullptr};
  Pn532* nfc{nullptr};
  Cc1101* cc1101{nullptr};
  Nrf24* nrf24{nullptr};
  SdBench* sdBench{nullptr};
  // Apps that other apps open directly (editor from files, chat from editor…).
  ChatApp* chatApp{nullptr};
  FilesApp* filesApp{nullptr};
  EditorApp* editorApp{nullptr};
  TerminalApp* terminalApp{nullptr};
  SettingsApp* settingsApp{nullptr};
  UsbApp* usbApp{nullptr};
  ScriptsApp* scriptsApp{nullptr};
  App* systemApp{nullptr};
  App* labApp{nullptr};
  App* talkApp{nullptr};
  App* pcVoiceApp{nullptr};
  App* remindersApp{nullptr};
  App* phoneApp{nullptr};
};
