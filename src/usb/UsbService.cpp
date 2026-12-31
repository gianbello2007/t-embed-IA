#include "usb/UsbService.h"

#include <Preferences.h>
#include <SD.h>
#include <USB.h>
#include <USBCDC.h>
#include <USBHIDKeyboard.h>
#include <driver/periph_ctrl.h>
#include <esp_system.h>
#include <soc/rtc_cntl_reg.h>
#include <soc/usb_serial_jtag_reg.h>

#include <new>

#include "hardware/SpiBus.h"

namespace {
constexpr const char* kNamespace = "tembed-usb";
// TinyUSB's pre-allocated PID for a CDC + HID device under Espressif's VID
// (0x4000 | CDC bit 0 | HID bit 2).  Distinct from the USB Serial/JTAG PID
// (0x1001), so the computer never confuses the two modes.
constexpr uint16_t kUsbPid = 0x4005;
constexpr uint32_t kReceiverFreshMs = 3000;

UsbService* instance = nullptr;

void onUsbEvent(void*, esp_event_base_t base, int32_t id, void*) {
  if (instance == nullptr || base != ARDUINO_USB_EVENTS) return;
  // Mount state comes from USB itself (operator bool); suspend is tracked here.
  if (id == ARDUINO_USB_SUSPEND_EVENT) {
    instance->markSuspended(true);
  } else if (id == ARDUINO_USB_RESUME_EVENT || id == ARDUINO_USB_STARTED_EVENT) {
    instance->markSuspended(false);
  }
}

void onKeyboardEvent(void*, esp_event_base_t base, int32_t id, void* data) {
  if (instance == nullptr || base != ARDUINO_USB_HID_KEYBOARD_EVENTS) return;
  if (id == ARDUINO_USB_HID_KEYBOARD_LED_EVENT && data != nullptr) {
    instance->markLeds(static_cast<arduino_usb_hid_keyboard_event_data_t*>(data)->leds);
  }
}
}  // namespace

const uint16_t UsbService::kSpeeds[kSpeedCount] = {8, 15, 30, 60, 120};

const char* UsbService::speedLabel(uint8_t index) {
  static const char* const kLabels[kSpeedCount] = {"muito lenta", "lenta", "normal", "rápida", "muito rápida"};
  return index < kSpeedCount ? kLabels[index] : "?";
}

const char* UsbService::newlineLabel(Newline mode) {
  switch (mode) {
    case Newline::kEnter: return "Enter";
    case Newline::kShiftEnter: return "Shift+Enter";
    case Newline::kSpace: return "espaço";
  }
  return "?";
}

// ------------------------------------------------------------------ CDC I/O

struct UsbService::Io : xfer::Sender::Io {
  USBCDC* cdc{nullptr};
  SpiBus* bus{nullptr};
  fs::File file;
  uint8_t* memory{nullptr};  // a recording, instead of a file
  size_t memorySize{0};

  size_t write(const uint8_t* data, size_t length) override { return cdc->write(data, length); }
  size_t read(uint8_t* out, size_t length) override {
    const int available = cdc->available();
    if (available <= 0) return 0;
    return cdc->read(out, length < static_cast<size_t>(available) ? length : static_cast<size_t>(available));
  }
  uint32_t now() override { return millis(); }
  size_t readFile(uint32_t offset, uint8_t* out, size_t length) override {
    if (memory != nullptr) {
      if (offset > memorySize || length > memorySize - offset) return 0;
      memcpy(out, memory + offset, length);
      return length;
    }
    if (!bus->lock(pdMS_TO_TICKS(2000))) return 0;
    size_t n = 0;
    if (file && file.seek(offset)) n = file.read(out, length);
    bus->unlock();
    return n;
  }
  bool isOpen() { return memory != nullptr || static_cast<bool>(file); }
  void close() {
    if (memory != nullptr) heap_caps_free(memory);
    memory = nullptr;
    memorySize = 0;
    if (!file) return;
    if (bus->lock(pdMS_TO_TICKS(2000))) {
      file.close();
      bus->unlock();
    }
  }
};

// ------------------------------------------------------------------ setup

void UsbService::begin(SpiBus& bus) {
  bus_ = &bus;
  instance = this;
  Preferences prefs;
  if (!prefs.begin(kNamespace, true)) return;  // first boot: defaults
  const uint8_t layout = prefs.getUChar("layout", static_cast<uint8_t>(prefs_.layout));
  prefs_.layout = layout < hid::kLayoutCount ? static_cast<hid::Layout>(layout) : hid::Layout::kAbnt2;
  prefs_.speed = prefs.getUChar("speed", prefs_.speed);
  if (prefs_.speed >= kSpeedCount) prefs_.speed = 2;
  prefs_.tabsAsSpaces = prefs.getBool("tabs", prefs_.tabsAsSpaces);
  prefs_.stripIndent = prefs.getBool("strip", prefs_.stripIndent);
  const uint8_t newline = prefs.getUChar("newline", 0);
  prefs_.newline = newline <= 2 ? static_cast<Newline>(newline) : Newline::kEnter;
  prefs.end();
}

void UsbService::savePrefs() {
  Preferences prefs;
  if (!prefs.begin(kNamespace, false)) return;
  prefs.putUChar("layout", static_cast<uint8_t>(prefs_.layout));
  prefs.putUChar("speed", prefs_.speed);
  prefs.putBool("tabs", prefs_.tabsAsSpaces);
  prefs.putBool("strip", prefs_.stripIndent);
  prefs.putUChar("newline", static_cast<uint8_t>(prefs_.newline));
  prefs.end();
}

bool UsbService::activate(const char*& error) {
  if (active_) return true;
  // Buffers first: if PSRAM is short, nothing has changed yet.
  void* senderMemory = psramAlloc(sizeof(xfer::Sender));
  void* ioMemory = psramAlloc(sizeof(Io));
  void* voiceMemory = psramAlloc(sizeof(voice::Link));
  if (senderMemory == nullptr || ioMemory == nullptr || voiceMemory == nullptr) {
    heap_caps_free(senderMemory);
    heap_caps_free(ioMemory);
    heap_caps_free(voiceMemory);
    error = "sem memória para o modo USB";
    return false;
  }
  // The console must never block once its port disappears.
  Serial.flush();
  Serial.setTxTimeoutMs(0);

  // Interfaces must exist before USB.begin() builds the descriptors.
  keyboard_ = new USBHIDKeyboard();
  cdc_ = new USBCDC();
  keyboard_->onEvent(onKeyboardEvent);
  keyboard_->begin();
  cdc_->setRxBufferSize(2048);  // a whole block of voice::Link data
  cdc_->enableReboot(false);  // DTR/RTS from the receiver never resets the board
  cdc_->begin();
  USB.onEvent(onUsbEvent);
  USB.VID(0x303A);
  USB.PID(kUsbPid);
  USB.productName("T-Embed AI");
  USB.manufacturerName("T-Embed AI");
  if (!USB.begin()) {
    // TinyUSB could not start; the PHY may already be gone, so only a restart
    // reliably returns to the console.
    error = "o USB não iniciou; reinicie a placa";
    return false;
  }

  io_ = new (ioMemory) Io();
  io_->cdc = cdc_;
  io_->bus = bus_;
  sender_ = new (senderMemory) xfer::Sender();
  sender_->begin(*io_, "T-Embed AI");
  voice_ = new (voiceMemory) voice::Link();
  voice_->begin(*sender_, *io_);
  active_ = true;
  xTaskCreatePinnedToCore(typerTask, "usb-type", 4096, this, 3, &typer_, 1);
  xTaskCreatePinnedToCore(transferTask, "usb-xfer", 6144, this, 2, &transfer_, 1);
  return true;
}

bool UsbService::mounted() const {
  return active_ && static_cast<bool>(USB);
}

void UsbService::restartToConsole() {
  cancel_ = true;
  cancelSend_ = true;
  delay(150);  // let the tasks send their last report / CANCEL
  if (active_) {
    // Same sequence the Arduino core uses before rebooting into the ROM
    // download mode: reset USB-OTG and hand the pads back to USB Serial/JTAG.
    periph_module_reset(PERIPH_USB_MODULE);
    periph_module_disable(PERIPH_USB_MODULE);
    CLEAR_PERI_REG_MASK(RTC_CNTL_USB_CONF_REG,
                        RTC_CNTL_SW_HW_USB_PHY_SEL | RTC_CNTL_SW_USB_PHY_SEL | RTC_CNTL_USB_PAD_ENABLE);
    SET_PERI_REG_MASK(USB_SERIAL_JTAG_CONF0_REG, USB_SERIAL_JTAG_USB_PAD_ENABLE);
    delay(100);
  }
  ESP.restart();
  for (;;) {
  }
}

// ------------------------------------------------------------------ typing

hid::Conversion UsbService::prepare(const char* text, size_t length, PVector<hid::Stroke>& out) const {
  while (length > 0 && (text[length - 1] == '\n' || text[length - 1] == '\r')) --length;
  hid::Options options;
  options.tabsAsSpaces = prefs_.tabsAsSpaces;
  options.stripIndent = prefs_.stripIndent;
  hid::Conversion conversion = hid::convert(prefs_.layout, text, length, out, options);
  if (prefs_.newline != Newline::kEnter) {
    for (hid::Stroke& stroke : out) {
      if (stroke.modifiers != 0 || stroke.key != hid::kKeyEnter) continue;
      stroke = prefs_.newline == Newline::kShiftEnter ? hid::Stroke{hid::kShift, hid::kKeyEnter}
                                                       : hid::Stroke{0, hid::kKeySpace};
    }
  }
  return conversion;
}

bool UsbService::typing() const {
  const TypeState state = typeState_;
  return state == TypeState::kTyping || state == TypeState::kPaused || state == TypeState::kWaitingHost;
}

bool UsbService::startTyping(PVector<hid::Stroke>& strokes) {
  if (!active_ || typing() || keyBusy_ || strokes.empty()) return false;
  job_.swap(strokes);
  strokes.clear();
  typed_ = 0;
  total_ = job_.size();
  paused_ = false;
  cancel_ = false;
  typeState_ = TypeState::kTyping;
  xTaskNotifyGive(typer_);
  return true;
}

UsbService::TypeStatus UsbService::typeStatus() const {
  TypeStatus status;
  status.state = typeState_;
  status.done = typed_;
  status.total = total_;
  return status;
}

bool UsbService::pressRelease(uint8_t modifiers, uint8_t key, uint32_t holdMs) {
  KeyReport report{};
  report.modifiers = modifiers;
  report.keys[0] = key;
  keyboard_->sendReport(&report);
  vTaskDelay(pdMS_TO_TICKS(holdMs));
  KeyReport release{};
  keyboard_->sendReport(&release);
  return true;
}

bool UsbService::tapKey(uint8_t modifiers, uint8_t key) {
  if (!active_ || typing() || !mounted()) return false;
  keyBusy_ = true;
  pressRelease(modifiers, key, 20);
  keyBusy_ = false;
  return true;
}

void UsbService::typerTask(void* arg) {
  static_cast<UsbService*>(arg)->typerLoop();
}

void UsbService::typerLoop() {
  for (;;) {
    ulTaskNotifyTake(pdTRUE, portMAX_DELAY);
    size_t index = 0;
    while (index < job_.size()) {
      if (cancel_) break;
      if (paused_) {
        typeState_ = TypeState::kPaused;
        vTaskDelay(pdMS_TO_TICKS(50));
        continue;
      }
      if (!mounted() || suspended_) {
        typeState_ = TypeState::kWaitingHost;  // cable out or computer asleep
        vTaskDelay(pdMS_TO_TICKS(100));
        continue;
      }
      typeState_ = TypeState::kTyping;
      const uint16_t rate = kSpeeds[prefs_.speed < kSpeedCount ? prefs_.speed : 2];
      const uint32_t period = 1000 / rate;  // read every stroke: speed changes apply at once
      const uint32_t hold = period / 2 > 4 ? period / 2 : 4;
      const hid::Stroke stroke = job_[index];
      pressRelease(stroke.modifiers, stroke.key, hold);
      vTaskDelay(pdMS_TO_TICKS(period > hold ? period - hold : 1));
      typed_ = ++index;
    }
    KeyReport release{};
    keyboard_->sendReport(&release);  // never leave a key or modifier down
    typeState_ = cancel_ ? TypeState::kCancelled : TypeState::kDone;
    PVector<hid::Stroke>().swap(job_);  // free the job, keep the count in typed_
  }
}

// ------------------------------------------------------------------ transfer

bool UsbService::receiverConnected() const {
  return active_ && helloSeen_ && millis() - lastHelloAt_ < kReceiverFreshMs;
}

bool UsbService::sending() const {
  if (requestPending_) return true;
  const xfer::Sender::State state = sendStatus().state;
  return state == xfer::Sender::State::kWaitingReceiver || state == xfer::Sender::State::kOffered ||
         state == xfer::Sender::State::kSending || state == xfer::Sender::State::kEnding;
}

bool UsbService::startSend(const char* path, const char*& error) {
  if (!active_) {
    error = "ative o modo USB primeiro";
    return false;
  }
  if (sending()) {
    error = "já há um envio em andamento";
    return false;
  }
  if (strlen(path) >= sizeof(request_)) {
    error = "caminho longo demais";
    return false;
  }
  portENTER_CRITICAL(&mux_);
  strcpy(request_, path);
  status_ = SendStatus();
  status_.state = xfer::Sender::State::kWaitingReceiver;
  snprintf(status_.name, sizeof(status_.name), "%s", strrchr(path, '/') ? strrchr(path, '/') + 1 : path);
  requestPending_ = true;
  portEXIT_CRITICAL(&mux_);
  cancelSend_ = false;
  return true;
}

bool UsbService::startVoice(uint8_t* wav, size_t bytes, const char*& error) {
  return startCommand(wav, bytes, xfer::Type::kVoiceOffer, error);
}

bool UsbService::startTask(const PString& json, const char*& error) {
  if (assistantConnected() && !assistantTasks_) {
    error = "atualize o T-Embed PC no computador";
    return false;
  }
  uint8_t* copy = static_cast<uint8_t*>(heap_caps_malloc(json.size(), MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT));
  if (copy == nullptr) {
    error = "sem memória para o pedido";
    return false;
  }
  memcpy(copy, json.data(), json.size());
  return startCommand(copy, json.size(), xfer::Type::kTaskOffer, error);
}

bool UsbService::commandActive() const {
  if (sending()) return true;
  const voice::Stage stage = voiceStatus().stage;
  return stage != voice::Stage::kNone && !voice::finished(stage);
}

bool UsbService::takeData(voice::DataKind& kind, PString& out) {
  PString data;
  portENTER_CRITICAL(&mux_);
  data.swap(voiceData_);
  kind = voiceDataKind_;
  portEXIT_CRITICAL(&mux_);
  if (data.empty()) return false;
  out.swap(data);
  return true;
}

bool UsbService::startCommand(uint8_t* wav, size_t bytes, xfer::Type offer, const char*& error) {
  error = nullptr;
  if (!active_) {
    error = "ative o modo USB primeiro";
  } else if (!assistantConnected()) {
    error = "abra o T-Embed PC no computador";
  } else if (sending()) {
    error = "já há um envio em andamento";
  }
  if (wav == nullptr || error != nullptr) {
    heap_caps_free(wav);
    if (error == nullptr) error = "não há gravação";
    return false;
  }
  PString old;  // freed outside the critical section
  portENTER_CRITICAL(&mux_);
  voiceWav_ = wav;
  voiceBytes_ = bytes;
  voiceOffer_ = offer;
  voiceData_.swap(old);
  status_ = SendStatus();
  status_.state = xfer::Sender::State::kWaitingReceiver;
  voiceStatus_ = voice::Status();
  voiceReply_ = 0;
  requestPending_ = true;
  portEXIT_CRITICAL(&mux_);
  cancelSend_ = false;
  return true;
}

void UsbService::cancelVoice() {
  // Both: the audio may finish between this call and the transfer task.
  voiceReply_ = 2;
  cancelSend_ = true;
}

voice::Status UsbService::voiceStatus() const {
  voice::Status copy;
  portENTER_CRITICAL(const_cast<portMUX_TYPE*>(&mux_));
  copy = voiceStatus_;
  portEXIT_CRITICAL(const_cast<portMUX_TYPE*>(&mux_));
  return copy;
}

void UsbService::publishVoice() {
  if (voice_->version() == voiceVersion_) return;
  voiceVersion_ = voice_->version();
  PString data;
  voice::DataKind kind = voice::DataKind::kText;
  const bool any = voice_->takeData(kind, data);
  portENTER_CRITICAL(&mux_);
  if (voiceWav_ == nullptr) {  // not while a new command waits
    voiceStatus_ = voice_->status();
    if (any) {
      voiceData_.swap(data);
      voiceDataKind_ = kind;
    }
  }
  portEXIT_CRITICAL(&mux_);
}

UsbService::SendStatus UsbService::sendStatus() const {
  SendStatus copy;
  portENTER_CRITICAL(const_cast<portMUX_TYPE*>(&mux_));
  copy = status_;
  portEXIT_CRITICAL(const_cast<portMUX_TYPE*>(&mux_));
  return copy;
}

void UsbService::publish() {
  SendStatus next;
  next.state = sender_->state();
  next.confirmed = sender_->bytesConfirmed();
  next.size = sender_->size();
  next.retries = sender_->retries();
  snprintf(next.saved, sizeof(next.saved), "%s", sender_->savedName().c_str());
  snprintf(next.error, sizeof(next.error), "%s", sender_->error());
  portENTER_CRITICAL(&mux_);
  next.startedAt = status_.startedAt;
  memcpy(next.name, status_.name, sizeof(next.name));
  if (!requestPending_) status_ = next;
  portEXIT_CRITICAL(&mux_);
}

void UsbService::transferTask(void* arg) {
  static_cast<UsbService*>(arg)->transferLoop();
}

void UsbService::transferLoop() {
  char path[sizeof(request_)];
  bool holdStatus = false;  // keeps an "could not open" result on screen
  for (;;) {
    if (requestPending_) {
      holdStatus = false;
      portENTER_CRITICAL(&mux_);
      memcpy(path, request_, sizeof(path));
      uint8_t* wav = voiceWav_;
      const size_t wavBytes = voiceBytes_;
      const xfer::Type offer = voiceOffer_;
      voiceWav_ = nullptr;
      portEXIT_CRITICAL(&mux_);
      io_->close();
      sender_->reset();
      if (wav != nullptr) {
        const uint32_t id = esp_random();
        io_->memory = wav;
        io_->memorySize = wavBytes;
        voice_->open(id);
        portENTER_CRITICAL(&mux_);
        status_.startedAt = millis();
        status_.size = wavBytes;
        requestPending_ = false;
        portEXIT_CRITICAL(&mux_);
        sender_->start(offer == xfer::Type::kTaskOffer ? "pedido.json" : "comando.wav", wavBytes, id, offer);
        continue;
      }
      voice_->close();
      const char* failure = nullptr;
      uint32_t size = 0;
      if (!bus_->lock(pdMS_TO_TICKS(3000))) {
        failure = "MicroSD ocupado";
      } else {
        io_->file = SD.open(path, FILE_READ);
        if (!io_->file || io_->file.isDirectory()) {
          failure = "não foi possível abrir o arquivo";
          if (io_->file) io_->file.close();
        } else {
          size = static_cast<uint32_t>(io_->file.size());
        }
        bus_->unlock();
      }
      const char* name = strrchr(path, '/') != nullptr ? strrchr(path, '/') + 1 : path;
      portENTER_CRITICAL(&mux_);
      status_.startedAt = millis();
      status_.size = size;
      if (failure != nullptr) {
        status_.state = xfer::Sender::State::kFailed;
        snprintf(status_.error, sizeof(status_.error), "%s", failure);
        holdStatus = true;
      }
      requestPending_ = false;
      portEXIT_CRITICAL(&mux_);
      if (failure == nullptr) sender_->start(name, size, esp_random());
    }
    if (cancelSend_) {
      cancelSend_ = false;
      if (sender_->active()) voice_->close();  // no command to follow any more
      sender_->cancel("cancelado na placa");
    }
    if (voiceReply_ != 0) {
      const bool accept = voiceReply_ == 1;
      voiceReply_ = 0;
      voice_->reply(accept);
    }
    sender_->poll(5);
    voice_->tick();
    publishVoice();
    const xfer::Sender::State state = sender_->state();
    if (!sender_->active() && io_->isOpen()) io_->close();
    helloSeen_ = sender_->receiverSeen();
    lastHelloAt_ = sender_->lastHelloAt();
    assistantSeen_ = sender_->assistantSeen();
    assistantTasks_ = sender_->assistantTasks();
    if (!requestPending_ && !holdStatus) publish();
    vTaskDelay(state == xfer::Sender::State::kSending || state == xfer::Sender::State::kEnding || voice_->receiving() ? 1
                                                                                                  : pdMS_TO_TICKS(10));
  }
}
