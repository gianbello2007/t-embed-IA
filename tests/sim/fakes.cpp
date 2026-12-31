// Fake services for the simulator: the same classes the firmware declares,
// with canned answers instead of hardware and network.  Compiled with
// -fno-access-control to fill their private state.
#include <SD.h>
#include <errno.h>
#include <lwip/sockets.h>
#include <WiFi.h>

#include "services/Paths.h"

#include "sim.h"
#include "ui/Gfx.h"

SerialStub Serial;
EspStub ESP;
WiFiStub WiFi;
SdStub SD;
int tftSpiHz = 40000000;

namespace sim {
uint32_t now = 5000;
float micLevel = 0;
bool cardReady = true;
bool usbActive = false;
std::vector<Conversation> chats;
std::vector<std::string> scriptOutput;
std::string pcRequest;
std::vector<InputEventType> presses;
int phoneSocket = -1;
uint32_t phoneRate = 0;
std::string ip = "192.168.0.24";
}  // namespace sim

uint32_t millis() { return sim::now; }
uint32_t micros() { return sim::now * 1000; }
void delay(uint32_t ms) { sim::now += ms; }
// A fixed date, so the pictures do not change from run to run:
// 2026-12-30 14:32 in Brasília.
extern "C" time_t __wrap_time(time_t* out) {
  const time_t value = 1798651920 + sim::now / 1000;
  if (out != nullptr) *out = value;
  return value;
}

// --------------------------------------------------------------- hardware
void SpiBus::begin() {}
bool SpiBus::lock(TickType_t) { return true; }
void SpiBus::unlock() {}

bool Storage::isMounted() const { return sim::cardReady; }
bool Storage::remount() { return sim::cardReady; }
uint64_t Storage::totalBytes() const { return SD.totalBytes(); }
uint64_t Storage::usedBytes() const { return SD.usedBytes(); }
uint64_t Storage::cardBytes() const { return 32010928128ULL; }
const char* Storage::lastError() const { return "cartão não encontrado"; }
const char* Storage::cardTypeLabel() const { return "SDHC"; }
namespace {
const char* const kFolders[] = {"/T-EMBED-AI", "/T-EMBED-AI/CHATS", "/T-EMBED-AI/SCRIPTS"};
}
bool Storage::isSystemPath(const char* path) {
  if (strcmp(path, "/") == 0) return true;
  for (const char* folder : kFolders) {
    if (strcmp(path, folder) == 0) return true;
  }
  return false;
}
size_t Storage::systemFolderCount() { return 3; }
const char* Storage::systemFolder(size_t index) { return kFolders[index]; }

const Battery::Reading& Battery::reading() const { return reading_; }
bool Battery::readDetails(Details& out) {
  out = Details();
  out.gaugeOk = out.chargerOk = true;
  out.averageMilliamps = -142;
  out.averageMilliwatts = -560;
  out.cycleCount = 38;
  out.designMah = 1300;
  out.internalTemperatureC = 33.5f;
  out.chargeMillivolts = 4200;
  out.chargeMilliamps = 512;
  out.reg14 = 0x06;
  return true;
}
const char* Battery::chargeLabel(Charge charge) { return charge == Charge::kFastCharge ? "Carregando" : "Sem carga"; }

const I2cDiagnostics& Diagnostics::i2c() const { return i2c_; }

void Display::setFastBus(bool fast) { tftSpiHz = fast ? 80000000 : 40000000; }
void Display::setBacklight(uint8_t level) { brightness_ = level; }
uint8_t Display::backlight() const { return brightness_; }
void Display::applyPanelOptions(bool, bool) {}
void Input::configure(bool, uint8_t) {}
void Input::emit(InputEventType type) { sim::presses.push_back(type); }

void Rgb::setActivity(bool active, uint32_t color) {
  activity_ = active;
  activityColor_ = color;
}
void Rgb::setBrightness(uint8_t) {}
void Rgb::beginScript() {}
void Rgb::setScriptPixel(int, uint8_t, uint8_t, uint8_t) {}
void Rgb::endScript() {}

bool Microphone::start() {
  recording_ = true;
  startedAt_ = millis();
  samples_ = 0;
  if (buffer_ == nullptr) {
    static uint8_t memory[kHeaderBytes + 32000 * 30]{};
    buffer_ = memory;
  }
  return true;
}
void Microphone::poll() {
  level_ += (sim::micLevel - level_) * 0.4f;
  samples_ = min<size_t>(kSampleRate * 30, elapsedMs() * 16);
}
void Microphone::stop() { recording_ = false; }
void Microphone::release() { samples_ = 0; }
bool Microphone::startStream() {
  if (!streaming_) sim::now += 25;  // installing the driver takes time on the board
  return streaming_ = true;
}
size_t Microphone::readStream(int16_t*, size_t) {
  level_ += (sim::micLevel - level_) * 0.4f;
  return 0;
}
void Microphone::stopStream() { streaming_ = false; }
uint8_t* Microphone::detach(size_t& bytes) {
  bytes = 0;
  return nullptr;
}
bool Microphone::full() const { return elapsedMs() >= kMaxSeconds * 1000; }
uint32_t Microphone::elapsedMs() const { return recording_ ? millis() - startedAt_ : durationMs(); }

bool Speaker::playProgram(audio::Program, uint32_t, uint32_t ms) {
  state_ = State::kPlaying;
  drainUntil_ = millis() + ms;
  return true;
}
bool Speaker::playPcm(const int16_t*, size_t) { return playProgram(audio::Program(), 0, 1000); }
bool Speaker::playStream(voice::PcmRing& ring, uint32_t rate) {
  state_ = State::kPlaying;
  stream_ = &ring;
  streamEnds_ = false;
  rate_ = rate;
  drainUntil_ = millis();  // sound taken from the queue up to here
  return true;
}
void Speaker::stop() {
  state_ = State::kIdle;
  stream_ = nullptr;
}
void Speaker::tick() {
  if (stream_ != nullptr) {
    int16_t block[256];
    while (drainUntil_ < millis()) {
      const size_t n = stream_->read(block, rate_ / 1000 * 8 * 2) / 2;
      drainUntil_ += 8;
      if (n == 0 && streamEnds_) {
        stop();
        return;
      }
      int peak = 0;
      for (size_t i = 0; i < n; ++i) peak = max<int>(peak, abs(block[i]));
      level_ = level_ * 0.7f + 0.3f * peak / 16000.0f;
    }
    return;
  }
  if (millis() >= drainUntil_) state_ = State::kIdle;
}
float Speaker::progress() const { return 0.4f; }
uint32_t Speaker::frequency() const { return 440; }
void Speaker::setVolume(uint8_t volume) { volume_ = volume; }

bool IrTransceiver::startReceiving() {
  receiving_ = true;
  last_.frame.protocol = ir::Protocol::kNec;
  last_.frame.address = 0x04;
  last_.frame.command = 0x08;
  last_.frame.bits = 32;
  last_.count = 67;
  for (uint16_t i = 0; i < last_.count; ++i) last_.pulses[i] = i == 0 ? 9000 : i == 1 ? 4500 : i % 4 == 3 ? 1690 : 560;
  return true;
}
void IrTransceiver::stopReceiving() { receiving_ = false; }
bool IrTransceiver::tick() {
  if (framesSeen_ > 0) return false;
  ++framesSeen_;
  last_.at = millis();
  return true;
}
bool IrTransceiver::send(const ir::Frame&) { return true; }

void Pn532::start() {
  state_ = State::kScanning;
  firmware_.ic = 0x32;
  firmware_.version = 1;
  firmware_.revision = 6;
}
void Pn532::stop() { state_ = State::kOff; }
void Pn532::hardReset() { start(); }
void Pn532::poll() { ++scans_; }
bool Pn532::takeCard(pn532::TypeACard& card) {
  if (!cardReady_) return false;
  cardReady_ = false;
  card = card_;
  return true;
}

Cc1101::Info Cc1101::probe() {
  Info info;
  info.responded = true;
  info.partnum = 0;
  info.version = 0x14;
  info.marcState = 1;
  return info;
}
bool Cc1101::startReceiving(size_t) { return receiving_ = true; }
bool Cc1101::readRssi(float& dbm, uint8_t& state) {
  dbm = -92.0f + 24.0f * fabsf(sinf(millis() / 400.0f)) * fabsf(sinf(millis() / 170.0f));
  state = 13;
  return true;
}
void Cc1101::sleep() { receiving_ = false; }
radio::Nrf24Probe Nrf24::probe() { return radio::Nrf24Probe(); }

bool SdBench::start() {
  phase_ = Phase::kWriting;
  offset_ = 0;
  return true;
}
void SdBench::step() {
  offset_ += kBlock;
  if (offset_ < kTotalBytes) return;
  phase_ = Phase::kDone;
  writeKBps_ = 812;
  readKBps_ = 1490;
}
void SdBench::cancel() { phase_ = Phase::kIdle; }
float SdBench::progress() const { return offset_ / static_cast<float>(kTotalBytes); }

// --------------------------------------------------------------- core
void PowerManager::update(uint32_t, bool) {}
bool PowerManager::wake() { return false; }
void PowerManager::settingsChanged() {}
void HealthMonitor::noteFrame(uint32_t) {
  ++frames_;
  averageFrameUs_ = 9000;
  worstFrameUs_ = 21000;
}
void HealthMonitor::log(const char*, ...) {}
PString HealthMonitor::report() { return "T-Embed AI\n"; }
bool HealthMonitor::saveReport(PString& path) {
  path = "/T-EMBED-AI/LOGS/diag.txt";
  return true;
}

// --------------------------------------------------------------- Wi-Fi
bool WiFiService::connected() const { return state_ == State::kConnected; }
WiFiService::State WiFiService::state() const { return state_; }
const char* WiFiService::stateLabel() const {
  switch (state_) {
    case State::kConnected: return "Conectado";
    case State::kConnecting: return "Conectando";
    case State::kScanning: return "Procurando";
    case State::kIdle: return "Aguardando";
    default: return "Desligado";
  }
}
bool WiFiService::configured() const { return knownCount_ > 0; }
uint8_t WiFiService::knownCount() const { return knownCount_; }
const char* WiFiService::knownSsid(uint8_t index) const { return known_[index].ssid; }
uint8_t WiFiService::scanCount() const { return scanCount_; }
const WiFiService::ScanResult& WiFiService::scanResult(uint8_t index) const { return scan_[index]; }
uint32_t WiFiService::scanCompletedAt() const { return scanCompletedAt_; }
void WiFiService::requestScan() { scanCompletedAt_ = millis(); }
void WiFiService::connectNow() { state_ = State::kConnecting; }
void WiFiService::disconnect() { state_ = State::kDisabled; }
int32_t WiFiService::rssi() const { return -54; }
const char* WiFiService::currentSsid() const { return connected() ? currentSsid_ : ""; }
String WiFiService::ipAddress() const { return sim::ip.c_str(); }
uint8_t WiFiService::lastReason() const { return lastReason_; }
uint16_t WiFiService::dropCount() const { return 0; }
WiFiService::AddResult WiFiService::addNetwork(const char*, const char*) { return AddResult::kAdded; }
bool WiFiService::forgetNetwork(const char*) { return true; }
void WiFiService::setBluetooth(bool) {}
size_t WiFiService::formatDiag(char* out, size_t n, bool) const { return snprintf(out, n, "Wi-Fi: %s\n", stateLabel()); }
WiFiService::Diag WiFiService::diag() const { return diag_; }
wifi::Advice WiFiService::advice() const {
  if (connected()) return {{"", "", ""}};
  wifi::Findings findings;
  findings.scanFinished = true;
  return wifi::advise(findings);
}

// --------------------------------------------------------------- AI
const char* mimeForPath(const char* path) {
  const char* dot = strrchr(path, '.');
  if (dot == nullptr) return nullptr;
  return strcmp(dot, ".png") == 0 ? "image/png" : "text/plain";
}
bool AiService::startChat(const Conversation&, const char*) {
  state_ = State::kWaiting;
  job_ = Job::kChat;
  startedAt_ = millis();
  settings_.provider = config_->prefs().provider;
  settings_.model = config_->model(settings_.provider);
  reply_.clear();
  return true;
}
bool AiService::startTranscription(const uint8_t*, size_t) {
  state_ = State::kWaiting;
  job_ = Job::kTranscribe;
  startedAt_ = millis();
  return true;
}
bool AiService::reserveAudio(bool) {
  static uint8_t memory[1 << 20];
  speech_.attach(memory, sizeof(memory));
  return true;
}
void AiService::releaseAudio() {
  if (!busy()) speech_.attach(nullptr, 0);
}
bool AiService::startTalk(const PString& system, bool resume, bool tools) {
  static uint8_t memory[1 << 16];
  if (!config_->hasKey(AiProviderId::kGemini)) {
    reply_.error = "Configure a chave do Google em Configurações → IA.";
    return false;
  }
  reply_.clear();
  reserveAudio(true);
  live_.begin(memory, sizeof(memory), resume);
  state_ = State::kStreaming;
  job_ = Job::kTalk;
  settings_.model = "gemini-3.8-live";
  settings_.system = system;
  settings_.tools = tools;
  return true;
}
bool AiService::startSpeech(const PString&) {
  reply_.clear();
  reserveAudio(false);
  state_ = State::kStreaming;
  job_ = Job::kSpeak;
  return true;
}
bool AiService::startSearch(const PString&) {
  reply_.clear();
  state_ = State::kWaiting;
  job_ = Job::kSearch;
  startedAt_ = millis();
  return true;
}
bool AiService::startModelList(AiProviderId) {
  state_ = State::kWaiting;
  return true;
}
void AiService::cancel() { state_ = State::kCancelled; }
void AiService::acknowledge() { state_ = State::kIdle; }
bool AiService::busy() const { return state() == State::kConnecting || state() == State::kWaiting || state() == State::kStreaming; }
bool AiService::finished() const { return state() == State::kDone || state() == State::kFailed || state() == State::kCancelled; }
size_t AiService::takeText(PString& into) {
  const size_t n = incoming_.size();
  into += incoming_;
  incoming_.clear();
  return n;
}
const char* AiService::stateLabel(State) { return "pensando…"; }

// The providers are never called; their virtual methods only have to exist.
#define SIM_PROVIDER(Class)                                                                                   \
  size_t Class::chatHeaders(HttpHeader*, const char*, const AiRequestSettings&) const { return 0; }           \
  void Class::writeChat(BodySink&, const Conversation&, const AiRequestSettings&) const {}                    \
  void Class::beginStream(const AiRequestSettings&) {}                                                        \
  bool Class::onEvent(const PString&, const PString&, AiReply&, const DeltaFn&) { return true; }              \
  void Class::endStream(AiReply&) {}                                                                          \
  bool Class::describeError(int, const String&, const AiRequestSettings&, AiReply&) const { return false; }   \
  String Class::modelsPath(const String&) const { return String(); }                                          \
  size_t Class::authHeaders(HttpHeader*, const char*) const { return 0; }                                     \
  String Class::parseModels(Stream&, PVector<AiModelInfo>&) const { return String(); }
SIM_PROVIDER(ClaudeProvider)
SIM_PROVIDER(GeminiProvider)
String GeminiProvider::chatPath(const AiRequestSettings&) const { return String(); }
int HttpsClient::BodyStream::available() { return 0; }
int HttpsClient::BodyStream::read() { return -1; }
int HttpsClient::BodyStream::peek() { return -1; }

bool ConversationStore::available() const { return sim::cardReady; }
bool ConversationStore::list(PVector<ConversationSummary>& out, size_t) {
  out.clear();
  for (const Conversation& c : sim::chats) {
    ConversationSummary s;
    s.id = c.id;
    s.title = c.title;
    s.updated = c.updated;
    s.messages = static_cast<uint16_t>(c.messages.size());
    out.push_back(s);
  }
  return true;
}
bool ConversationStore::load(const char* id, Conversation& out) {
  for (const Conversation& c : sim::chats) {
    if (c.id == id) {
      out = c;
      return true;
    }
  }
  return false;
}
bool ConversationStore::save(Conversation&) { return true; }
bool ConversationStore::remove(const char*) { return true; }
void ConversationStore::newId(char* out, size_t size) { snprintf(out, size, "20261230-1432-0000"); }

// --------------------------------------------------------------- USB
const uint16_t UsbService::kSpeeds[kSpeedCount] = {8, 15, 30, 60, 120};
const char* UsbService::speedLabel(uint8_t) { return "normal"; }
const char* UsbService::newlineLabel(Newline) { return "Enter"; }
void UsbService::savePrefs() {}
bool UsbService::mounted() const { return active_; }
bool UsbService::receiverConnected() const { return helloSeen_; }
bool UsbService::activate(const char*&) { return active_ = true; }
void UsbService::restartToConsole() { exit(0); }
hid::Conversion UsbService::prepare(const char* text, size_t length, PVector<hid::Stroke>& out) const {
  out.assign(length, hid::Stroke());
  hid::Conversion result;
  result.characters = utf8::count(text);
  return result;
}
bool UsbService::startTyping(PVector<hid::Stroke>& strokes) {
  total_ = strokes.size();
  typed_ = 0;
  typeState_ = TypeState::kTyping;
  return true;
}
UsbService::TypeStatus UsbService::typeStatus() const {
  TypeStatus status;
  status.state = typeState_;
  status.done = typed_;
  status.total = total_;
  return status;
}
bool UsbService::typing() const { return typeState_ == TypeState::kTyping; }
bool UsbService::tapKey(uint8_t, uint8_t) { return true; }
bool UsbService::startSend(const char*, const char*&) {
  status_.state = xfer::Sender::State::kWaitingReceiver;
  return true;
}
bool UsbService::startVoice(uint8_t*, size_t, const char*&) {
  status_.state = xfer::Sender::State::kSending;
  return true;
}
void UsbService::cancelVoice() {
  if (voiceStatus_.stage != voice::Stage::kNone) voiceStatus_.stage = voice::Stage::kCancelled;
}
bool UsbService::startTask(const PString& json, const char*& error) {
  if (!assistantTasks_) {
    error = "atualize o T-Embed PC no computador";
    return false;
  }
  sim::pcRequest.assign(json.data(), json.size());
  status_ = SendStatus();
  status_.state = xfer::Sender::State::kDone;
  voiceStatus_ = voice::Status();
  voiceStatus_.stage = voice::Stage::kThinking;
  voiceReply_ = 0;
  return true;
}
bool UsbService::sending() const { return status_.state == xfer::Sender::State::kSending; }
bool UsbService::commandActive() const {
  return voiceStatus_.stage != voice::Stage::kNone && !voice::finished(voiceStatus_.stage);
}
bool UsbService::takeData(voice::DataKind& kind, PString& out) {
  if (voiceData_.empty()) return false;
  kind = voiceDataKind_;
  out.swap(voiceData_);
  voiceData_.clear();
  return true;
}
voice::Status UsbService::voiceStatus() const { return voiceStatus_; }
UsbService::SendStatus UsbService::sendStatus() const { return status_; }

// --------------------------------------------------------------- phone
// Everything above the radio is the real code (src/phone); Bluetooth itself
// is a TCP connection made by the app or its tests (sim --serve).
namespace phone {
bool BleLink::start(TaskHandle_t, const char*&) { return running_ = true; }
void BleLink::stop() { running_ = false; }
const char* BleLink::takeRefusal() { return ""; }
uint8_t BleLink::phones() const { return connections_ > 0 ? 1 : 0; }
void BleLink::forgetPhones() { connections_ = 0; }
void BleLink::serve(uint32_t connection) { serving_ = connection; }
void BleLink::close() {
  ready_ = false;
  code_ = 0;
  if (sim::phoneSocket >= 0) ::close(sim::phoneSocket);
  sim::phoneSocket = -1;
}
size_t BleLink::chunk() const { return 982; }
size_t BleLink::read(uint8_t* out, size_t size) {
  if (!open() || sim::phoneSocket < 0) return 0;
  const ssize_t n = recv(sim::phoneSocket, out, size, MSG_DONTWAIT);
  if (n == 0 || (n < 0 && errno != EAGAIN && errno != EWOULDBLOCK)) close();
  return n > 0 ? static_cast<size_t>(n) : 0;
}
bool BleLink::write(const uint8_t* data, size_t size) {
  if (sim::phoneRate > 0) usleep(static_cast<useconds_t>(size * 1000000ULL / sim::phoneRate));
  while (size > 0) {
    if (!open() || sim::phoneSocket < 0) return false;
    const ssize_t n = send(sim::phoneSocket, data, size, MSG_NOSIGNAL);
    if (n <= 0) {
      close();
      return false;
    }
    data += n;
    size -= static_cast<size_t>(n);
  }
  return true;
}
}  // namespace phone

// --------------------------------------------------------------- scripts
constexpr uint32_t ScriptRunner::kTimeoutSeconds[];
constexpr uint16_t ScriptRunner::kHeapKb[];
extern "C" const char* script_python_version(void) { return "MicroPython 1.29.0"; }
extern "C" const char* script_js_version(void) { return "QuickJS-ng 0.15.1"; }
void ScriptRunner::savePrefs() {}
bool ScriptRunner::start(Job&& job, char*, size_t) {
  job_ = std::move(job);
  state_ = State::kRunning;
  startedAt_ = millis();
  return true;
}
void ScriptRunner::stop() { state_ = State::kFinished; }
void ScriptRunner::finish() { state_ = State::kIdle; }
bool ScriptRunner::takeInputRequest(PString&) { return false; }
void ScriptRunner::answer(bool, const char*) {}
bool ScriptRunner::takeOutput(PVector<Chunk>& out) {
  out.clear();
  for (const std::string& text : sim::scriptOutput) {
    Chunk chunk;
    chunk.text = text.c_str();
    out.push_back(chunk);
  }
  sim::scriptOutput.clear();
  return !out.empty();
}
uint32_t ScriptRunner::elapsedMs() const { return millis() - startedAt_; }
const char* ScriptRunner::langName(Lang lang) { return lang == Lang::kPython ? "Python" : "JavaScript"; }
const char* ScriptRunner::engineName(Lang lang) {
  return lang == Lang::kPython ? script_python_version() : script_js_version();
}
const char* ScriptRunner::aiRuntimeNote(Lang) { return ""; }
const char* ScriptRunner::defaultFolder(Lang lang) {
  return lang == Lang::kPython ? "/T-EMBED-AI/SCRIPTS/PYTHON" : "/T-EMBED-AI/SCRIPTS/JAVASCRIPT";
}
const char* ScriptRunner::extension(Lang lang) { return lang == Lang::kPython ? "py" : "js"; }
bool ScriptRunner::langForPath(const char* path, Lang& out) {
  const char* extension = paths::extension(path);
  out = strcmp(extension, "js") == 0 ? Lang::kJavaScript : Lang::kPython;
  return strcmp(extension, "js") == 0 || strcmp(extension, "py") == 0;
}
bool ScriptRunner::langForTag(const char* tag, Lang& out) {
  out = strcmp(tag, "javascript") == 0 ? Lang::kJavaScript : Lang::kPython;
  return strcmp(tag, "javascript") == 0 || strcmp(tag, "python") == 0;
}
void ScriptRunner::timeoutLabel(uint8_t, char* out, size_t size) { snprintf(out, size, "1 min"); }
const char* ScriptRunner::filesLabel(ScriptSandbox::Files) { return "ler a pasta"; }
