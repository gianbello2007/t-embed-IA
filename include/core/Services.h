#pragma once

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
class Diagnostics;
class Display;
class Gfx;
class Input;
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
  ScriptRunner* scripts{nullptr};
  // Apps that other apps open directly (editor from files, chat from editor…).
  ChatApp* chatApp{nullptr};
  FilesApp* filesApp{nullptr};
  EditorApp* editorApp{nullptr};
  TerminalApp* terminalApp{nullptr};
  SettingsApp* settingsApp{nullptr};
  UsbApp* usbApp{nullptr};
  ScriptsApp* scriptsApp{nullptr};
  App* systemApp{nullptr};
};
