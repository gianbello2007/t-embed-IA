#include "core/System.h"

#include <esp_heap_caps.h>

#include "core/Event.h"
#include "core/Version.h"
#include "ui/Theme.h"

void System::begin() {
  board_.begin();
  Serial.printf("\nT-Embed AI v%s iniciando\n", kFirmwareVersion);
  // The screen comes first: whatever fails later, the title and the step in
  // progress are visible without a serial cable.
  health_.begin();
  health_.stage("tela");
  display_.begin();
  char line[48];
  snprintf(line, sizeof(line), "v%s", kFirmwareVersion);
  display_.bootText(0, line, TFT_DARKGREY);
  if (health_.interruptedStage()[0] != '\0') {
    snprintf(line, sizeof(line), "Boot anterior parou em: %s", health_.interruptedStage());
    display_.bootText(1, line, TFT_YELLOW);
  }
  Serial.printf("PSRAM: %s, %u KB livres\n", psramFound() ? "encontrada" : "ausente",
                heap_caps_get_free_size(MALLOC_CAP_SPIRAM) / 1024);
  const bool safeMode = health_.safeMode();

  step("apps");
  const bool appsReady = createApps();

  step("ajustes");
  settings_.begin();
  const SettingsData& cfg = settings_.data();
  display_.applyPanelOptions(cfg.invertColors, cfg.swapRedBlue);
  Display::setFastBus(cfg.fastDisplay && !safeMode);

  step("entrada");
  spiBus_.begin();
  events_ = xQueueCreate(32, sizeof(InputEvent));
  input_.begin(events_);
  input_.configure(cfg.invertEncoder, cfg.encoderStep);

  step("LEDs");
  rgb_.begin();
  rgb_.setBrightness(cfg.ledBrightness);

  step("microSD");
  const bool storageAvailable = storage_.begin(display_.spi());
  step("arquivos");
  files_.begin(storage_, spiBus_);
  if (storageAvailable && !safeMode) files_.recover();  // safe mode leaves the journal for a normal boot
  step("sensores");
  diagnostics_.begin();
  battery_.begin(diagnostics_.i2c().bq27220, diagnostics_.i2c().bq25896);
  step("hora");
  clock_.begin(settings_.timezonePosix());
  step("Wi-Fi");
  wifi_.begin(!safeMode);
  step("IA");
  aiConfig_.begin();
  chats_.begin(storage_, spiBus_);
  ai_.begin(aiConfig_, wifi_, spiBus_);
  step("console");
  console_.begin(wifi_, battery_, aiConfig_);
  console_.setHealth(&health_);
  step("USB");
  usb_.begin(spiBus_);
  step("scripts");
  scripts_.begin(files_, rgb_);
  step("lembretes");
  reminders_.begin(clock_);
  step("CC1101 e nRF24");
  cc1101_.begin(display_.spi(), spiBus_);
  health_.noteCc1101(cc1101_.powerDown());  // idle CC1101 draws ~1.7 mA; asleep, ~200 nA
  nrf24_.begin(display_.spi(), spiBus_);
  sdBench_.begin(storage_, spiBus_);

  step("interface");
  power_.begin(display_, rgb_, settings_, spiBus_);
  services_.health = &health_;
  services_.power = &power_;
  services_.apps = &apps_;
  services_.gfx = &gfx_;
  services_.display = &display_;
  services_.input = &input_;
  services_.rgb = &rgb_;
  services_.spi = &spiBus_;
  services_.storage = &storage_;
  services_.diagnostics = &diagnostics_;
  services_.battery = &battery_;
  services_.wifi = &wifi_;
  services_.settings = &settings_;
  services_.clock = &clock_;
  services_.aiConfig = &aiConfig_;
  services_.ai = &ai_;
  services_.chats = &chats_;
  services_.mic = &mic_;
  services_.files = &files_;
  services_.clipboard = &clipboard_;
  services_.usb = &usb_;
  services_.scripts = &scripts_;
  services_.reminders = &reminders_;
  services_.signals = &signals_;
  services_.toolbox = toolbox_.get();
  services_.speaker = &speaker_;
  services_.ir = &ir_;
  services_.nfc = &nfc_;
  services_.cc1101 = &cc1101_;
  services_.nrf24 = &nrf24_;
  services_.sdBench = &sdBench_;
  services_.chatApp = chatApp_.get();
  services_.filesApp = filesApp_.get();
  services_.editorApp = editorApp_.get();
  services_.terminalApp = terminalApp_.get();
  services_.settingsApp = settingsApp_.get();
  services_.usbApp = usbApp_.get();
  services_.scriptsApp = scriptsApp_.get();
  services_.systemApp = systemApp_.get();
  services_.labApp = labApp_.get();
  services_.talkApp = talkApp_.get();
  services_.pcVoiceApp = pcVoiceApp_.get();
  services_.remindersApp = remindersApp_.get();
  services_.phone = &phone_;
  services_.phoneApp = phoneApp_.get();
  health_.attach(services_);

  if (!appsReady || !gfx_.begin(display_.tft())) {
    TFT_eSPI& tft = display_.tft();
    tft.fillScreen(TFT_BLACK);
    tft.setTextColor(TFT_RED, TFT_BLACK);
    tft.drawString("Sem memoria para a interface (PSRAM?)", 8, 70, 2);
    rgb_.setStatus(LedStatus::kError);
    health_.finishBoot();
    health_.startWatchdog();
    return;
  }

  chatApp_->begin(aiConfig_, ai_, chats_, mic_);
  aiSettingsApp_->begin(aiConfig_, ai_);
  settingsApp_->setAiPage(aiSettingsApp_.get());
  filesApp_->begin(files_);
  editorApp_->begin(ai_);
  terminalApp_->begin(aiConfig_, ai_, chats_, files_);
  usbApp_->begin(usb_);
  usbApp_->attach(&services_);  // other apps open its screens before it is ever shown
  scriptsApp_->begin(scripts_);
  scriptsApp_->attach(&services_);  // same: files, editor, terminal and chat run scripts through it
  pcVoiceApp_->begin(mic_, usb_);
  talkApp_->begin(aiConfig_, ai_, chats_, mic_, speaker_);
  signals_.begin(services_);
  toolbox_->begin(services_);
  alertApp_->attach(&services_);  // it opens by itself
  home_.add(chatApp_.get());
  home_.add(talkApp_.get());
  home_.add(pcVoiceApp_.get());
  home_.add(phoneApp_.get());
  home_.add(remindersApp_.get());
  home_.add(terminalApp_.get());
  home_.add(filesApp_.get());
  home_.add(editorApp_.get());
  home_.add(scriptsApp_.get());
  home_.add(usbApp_.get());
  home_.add(labApp_.get());
  home_.add(systemApp_.get());
  home_.add(settingsApp_.get());
  apps_.begin(services_, &home_);
  step("Bluetooth");
  phone_.begin(services_, !safeMode);
  display_.setBacklight(cfg.brightness);
  rgb_.setStatus(storageAvailable && !safeMode ? LedStatus::kReady : LedStatus::kWarning);
  if (safeMode) {
    apps_.toast("Modo de segurança: veja Sistema", theme::kWarning, 6000);
  }

  Serial.printf("microSD: %s\n", storageAvailable ? "montado" : storage_.lastError());
  const I2cDiagnostics& i2c = diagnostics_.i2c();
  Serial.printf("I2C: %u dispositivos; PN532=%d BQ27220=%d BQ25896=%d\n", i2c.deviceCount,
                i2c.pn532, i2c.bq27220, i2c.bq25896);
  // Turns and presses made while booting are not meant for the interface.
  if (events_ != nullptr) xQueueReset(events_);
  health_.finishBoot();
  health_.startWatchdog();
}

void System::step(const char* name) {
  health_.stage(name);
  // Before the interface takes over the screen, show the step in progress.
  if (!gfx_.ready()) {
    char line[48];
    snprintf(line, sizeof(line), "Iniciando: %s", name);
    display_.bootText(2, line, TFT_LIGHTGREY);
  }
}

bool System::createApps() {
  const bool ok = chatApp_.create() && filesApp_.create() && editorApp_.create() && terminalApp_.create() &&
                  usbApp_.create() && scriptsApp_.create() && settingsApp_.create() && aiSettingsApp_.create() &&
                  systemApp_.create() && labApp_.create() && pcVoiceApp_.create() && phoneApp_.create() && talkApp_.create() &&
                  remindersApp_.create() && alertApp_.create() && toolbox_.create();
  const unsigned inPsram = chatApp_.inPsram() + filesApp_.inPsram() + editorApp_.inPsram() + terminalApp_.inPsram() +
                           usbApp_.inPsram() + scriptsApp_.inPsram() + settingsApp_.inPsram() +
                           aiSettingsApp_.inPsram() + systemApp_.inPsram() + labApp_.inPsram() +
                           pcVoiceApp_.inPsram() + phoneApp_.inPsram() + talkApp_.inPsram() + remindersApp_.inPsram() + alertApp_.inPsram() +
                           toolbox_.inPsram();
  Serial.printf("Apps: %s, %u de 16 na PSRAM\n", ok ? "criados" : "SEM MEMÓRIA", inPsram);
  return ok;
}

void System::tick() {
  // Input events come from the input task (Input::begin).
  InputEvent event{};
  while (events_ != nullptr && xQueueReceive(events_, &event, 0) == pdTRUE) {
    if (gfx_.ready()) apps_.handle(event);
  }

  wifi_.setLowPower(power_.screenOff());
  wifi_.tick();
  char wifiLine[96];
  while (wifi_.takeLogLine(wifiLine, sizeof(wifiLine))) health_.log("Wi-Fi: %s", wifiLine);
  battery_.tick();
  console_.tick();
  clock_.tick(wifi_);
  reminders_.tick();
  if (gfx_.ready()) {
    signals_.tick();
    toolbox_->tick();
    alertApp_->service();
    chatApp_->service();
    terminalApp_->service();
    talkApp_->service();
    apps_.tick();
    phone_.tick();
  }
  rgb_.tick();
  health_.tick();
  // With the screen off nothing is drawn: a slower loop saves power; the
  // input task keeps reading the encoder and buttons.
  vTaskDelay(power_.screenOff() ? pdMS_TO_TICKS(20) : 1);
}
