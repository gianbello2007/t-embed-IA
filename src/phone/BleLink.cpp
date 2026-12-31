#include "phone/BleLink.h"

#include <NimBLEDevice.h>
#include <esp_heap_caps.h>
#include <esp_random.h>

#include "nimble/porting/nimble/include/os/os_mbuf.h"

namespace phone {

const char* const BleLink::kService = "7e3b0001-5d1c-4c5a-9f27-2a6d9c1e7b10";
const char* const BleLink::kToBoard = "7e3b0002-5d1c-4c5a-9f27-2a6d9c1e7b10";
const char* const BleLink::kToPhone = "7e3b0003-5d1c-4c5a-9f27-2a6d9c1e7b10";

namespace {

constexpr const char* kName = "T-Embed";
constexpr uint32_t kWriteTimeoutMs = 6000;
// Buffers left for the Bluetooth stack's own answers.
constexpr int kSpareBuffers = 6;

NimBLECharacteristic* toPhone = nullptr;

void put(uint8_t* ring, size_t mask, uint32_t at, const uint8_t* data, size_t size) {
  const size_t from = at & mask;
  const size_t first = min(size, mask + 1 - from);
  memcpy(ring + from, data, first);
  memcpy(ring, data + first, size - first);
}

}  // namespace

// Runs in the Bluetooth task.
class BleEvents : public NimBLEServerCallbacks, public NimBLECharacteristicCallbacks {
 public:
  explicit BleEvents(BleLink& link) : link_(link) {}

  void onConnect(NimBLEServer* server, NimBLEConnInfo& info) override {
    const uint16_t handle = info.getConnHandle();
    if (link_.handle_ != 0xFFFF) {  // one phone at a time
      server->disconnect(handle);
      return;
    }
    link_.handle_ = handle;
    server->setDataLen(handle, 251);
    server->updatePhy(handle, BLE_GAP_LE_PHY_2M_MASK, BLE_GAP_LE_PHY_2M_MASK, 0);
  }

  void onDisconnect(NimBLEServer*, NimBLEConnInfo& info, int) override {
    if (info.getConnHandle() == link_.handle_) link_.lost();
  }

  void onMTUChange(uint16_t mtu, NimBLEConnInfo& info) override {
    if (info.getConnHandle() != link_.handle_) return;
    const uint16_t room = mtu - 3;
    // Two whole radio packets (251 bytes each, less L2CAP and ATT headers)
    // go faster than two and a bit.
    link_.packet_ = room >= 495 ? 495 : min<uint16_t>(room, BleLink::kPacketMax);
  }

  uint32_t onPassKeyDisplay() override {
    const uint32_t code = 100000 + esp_random() % 900000;
    if (link_.pairing_) {
      link_.code_ = code;
    } else {
      // Nobody will see this code, so the attempt fails.
      link_.refusal_ = "Abra o app Celular no T-Embed para parear";
      NimBLEDevice::getServer()->disconnect(link_.handle_);
    }
    return code;
  }

  void onAuthenticationComplete(NimBLEConnInfo& info) override {
    if (info.getConnHandle() != link_.handle_) return;
    link_.code_ = 0;
    if (info.isEncrypted() && info.isAuthenticated() && info.isBonded()) {
      link_.secure_ = true;
      link_.becomeReady();
      return;
    }
    if (link_.refusal_ == nullptr) link_.refusal_ = "O código não conferiu";
    NimBLEDevice::getServer()->disconnect(info.getConnHandle());
  }

  void onSubscribe(NimBLECharacteristic*, NimBLEConnInfo& info, uint16_t value) override {
    if (info.getConnHandle() != link_.handle_) return;
    link_.listening_ = (value & 1) != 0;
    link_.becomeReady();
  }

  void onWrite(NimBLECharacteristic* characteristic, NimBLEConnInfo& info) override {
    if (info.getConnHandle() != link_.handle_ || !link_.secure_) return;
    const NimBLEAttValue value = characteristic->getValue();
    link_.received(value.data(), value.length());
  }

 private:
  BleLink& link_;
};

bool BleLink::start(TaskHandle_t task, const char*& why) {
  if (running_) return true;
  const uint32_t before = heap_caps_get_free_size(MALLOC_CAP_INTERNAL);
  if (before < kMemoryNeeded) {
    why = "Pouca memória: feche o que está em uso e tente de novo";
    return false;
  }
  if (ring_ == nullptr) ring_ = static_cast<uint8_t*>(psramAlloc(kRing));
  if (ring_ == nullptr) {
    why = "Sem memória para o Bluetooth";
    return false;
  }
  task_ = task;
  lost();
  static BleEvents events(*this);
  if (!NimBLEDevice::init(kName)) {
    why = "O Bluetooth não ligou. Reinicie a placa";
    return false;
  }
  NimBLEDevice::setMTU(517);
  NimBLEDevice::setDefaultPhy(BLE_GAP_LE_PHY_1M_MASK | BLE_GAP_LE_PHY_2M_MASK, BLE_GAP_LE_PHY_1M_MASK | BLE_GAP_LE_PHY_2M_MASK);
  // Keep the phone, protect against a third party in the middle, and only
  // the modern key exchange.
  NimBLEDevice::setSecurityAuth(true, true, true);
  NimBLEDevice::setSecurityIOCap(BLE_HS_IO_DISPLAY_ONLY);
  NimBLEDevice::setSecurityInitKey(BLE_SM_PAIR_KEY_DIST_ENC | BLE_SM_PAIR_KEY_DIST_ID);
  NimBLEDevice::setSecurityRespKey(BLE_SM_PAIR_KEY_DIST_ENC | BLE_SM_PAIR_KEY_DIST_ID);

  NimBLEServer* server = NimBLEDevice::createServer();
  server->setCallbacks(&events, false);
  server->advertiseOnDisconnect(true);
  NimBLEService* service = server->createService(kService);
  // The write needs the encrypted link; the read property (never used for
  // data) makes subscribing ask for it too.
  NimBLECharacteristic* toBoard = service->createCharacteristic(
      kToBoard, NIMBLE_PROPERTY::WRITE_NR | NIMBLE_PROPERTY::WRITE_ENC | NIMBLE_PROPERTY::WRITE_AUTHEN, 512);
  toPhone = service->createCharacteristic(
      kToPhone, NIMBLE_PROPERTY::NOTIFY | NIMBLE_PROPERTY::READ | NIMBLE_PROPERTY::READ_ENC | NIMBLE_PROPERTY::READ_AUTHEN,
      512);
  toBoard->setCallbacks(&events);
  toPhone->setCallbacks(&events);
  server->start();

  NimBLEAdvertising* advertising = NimBLEDevice::getAdvertising();
  advertising->addServiceUUID(kService);
  advertising->setName(kName);
  advertising->enableScanResponse(true);
  advertising->setMinInterval(160);  // 100 ms: found at once, and cheap
  advertising->setMaxInterval(240);
  advertising->start();
  running_ = true;
  Serial.printf("Bluetooth ligado: %u KB de memória interna antes, %u KB depois (maior bloco %u KB)\n",
                static_cast<unsigned>(before / 1024),
                static_cast<unsigned>(heap_caps_get_free_size(MALLOC_CAP_INTERNAL) / 1024),
                static_cast<unsigned>(heap_caps_get_largest_free_block(MALLOC_CAP_INTERNAL) / 1024));
  return true;
}

void BleLink::stop() {
  if (!running_) return;
  running_ = false;
  close();
  toPhone = nullptr;
  NimBLEDevice::deinit(true);
  lost();
}

const char* BleLink::takeRefusal() {
  const char* why = refusal_.exchange(nullptr);
  return why != nullptr ? why : "";
}

uint8_t BleLink::phones() const { return running_ ? static_cast<uint8_t>(NimBLEDevice::getNumBonds()) : 0; }

void BleLink::forgetPhones() {
  if (!running_) return;
  close();
  NimBLEDevice::deleteAllBonds();
}

void BleLink::becomeReady() {
  if (ready_ || !secure_ || !listening_) return;
  head_ = 0;
  tail_ = 0;
  expected_ = 0;
  ++connections_;
  ready_ = true;
  if (task_ != nullptr) xTaskNotifyGive(task_);
}

void BleLink::lost() {
  ready_ = false;
  secure_ = false;
  listening_ = false;
  code_ = 0;
  handle_ = 0xFFFF;
  packet_ = 20;
  if (task_ != nullptr) xTaskNotifyGive(task_);
}

void BleLink::received(const uint8_t* data, size_t size) {
  if (size < 2) return;
  const uint32_t head = head_;
  if (data[0] != expected_ || kRing - (head - tail_) < size - 1) {
    // Something was lost, or the phone sent past its window.
    close();
    return;
  }
  ++expected_;
  put(ring_, kRing - 1, head, data + 1, size - 1);
  head_ = head + size - 1;
  if (task_ != nullptr) xTaskNotifyGive(task_);
}

void BleLink::serve(uint32_t connection) {
  serving_ = connection;
  sent_ = 0;
}

size_t BleLink::read(uint8_t* out, size_t size) {
  if (!open()) return 0;
  const uint32_t tail = tail_;
  const size_t n = min<size_t>(size, head_ - tail);
  const size_t from = tail & (kRing - 1);
  const size_t first = min(n, kRing - from);
  memcpy(out, ring_ + from, first);
  memcpy(out + first, ring_, n - first);
  tail_ = tail + n;
  return n;
}

size_t BleLink::chunk() const {
  // The frame (its header and the packet counters included) fills whole
  // packets: two of them, so a press in between waits little.
  return min<size_t>(2 * (packet_ - 1) - kHeader - 2, 1024);
}

bool BleLink::write(const uint8_t* data, size_t size) {
  uint8_t packet[kPacketMax];
  if (!open()) return false;
  while (size > 0) {
    const size_t n = min<size_t>(size, packet_ - 1);
    packet[0] = sent_;
    memcpy(packet + 1, data, n);
    const uint32_t started = millis();
    // The stack has no buffers left when the radio cannot keep up.
    while (os_msys_num_free() < kSpareBuffers || !toPhone->notify(packet, n + 1, handle_)) {
      if (!open() || millis() - started > kWriteTimeoutMs) {
        close();
        return false;
      }
      vTaskDelay(pdMS_TO_TICKS(2));
    }
    ++sent_;
    data += n;
    size -= n;
  }
  return true;
}

void BleLink::close() {
  const uint16_t handle = handle_;
  ready_ = false;
  if (handle != 0xFFFF && NimBLEDevice::isInitialized()) NimBLEDevice::getServer()->disconnect(handle);
}

}  // namespace phone
