#pragma once

class AiConfig;
class AiService;
class AppManager;
class ConversationStore;
class Microphone;
class Battery;
class Diagnostics;
class Display;
class Gfx;
class Input;
class Rgb;
class Settings;
class SpiBus;
class Storage;
class TimeService;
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
};
