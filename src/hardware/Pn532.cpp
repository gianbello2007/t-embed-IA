#include "hardware/Pn532.h"

#include <Wire.h>

#include "BoardPins.h"

namespace {
constexpr uint32_t kAckTimeoutMs = 30;
constexpr uint32_t kResponseTimeoutMs = 1500;  // InListPassiveTarget with limited retries
constexpr uint32_t kScanPauseMs = 250;
constexpr uint8_t kReadyByte = 0x01;
}  // namespace

void Pn532::fail(const char* message) {
  error_ = message;
  state_ = State::kError;
  step_ = Step::kNone;
  waitingAck_ = false;
}

bool Pn532::send(uint8_t command, const uint8_t* data, size_t length, Step next) {
  uint8_t frame[pn532::kMaxFrame];
  const size_t n = pn532::buildCommand(command, data, length, frame, sizeof(frame));
  if (n == 0) {
    fail("comando grande demais");
    return false;
  }
  Wire.beginTransmission(pins::kPn532Address);
  Wire.write(frame, n);
  if (Wire.endTransmission() != 0) {
    // The first write after power-up may only wake the chip: try once more.
    delay(2);
    Wire.beginTransmission(pins::kPn532Address);
    Wire.write(frame, n);
    if (Wire.endTransmission() != 0) {
      fail("PN532 não respondeu no I²C (0x24)");
      return false;
    }
  }
  command_ = command;
  step_ = next;
  waitingAck_ = true;
  sentAt_ = millis();
  return true;
}

bool Pn532::ready() {
  // On I2C every read starts with a status byte: 0x01 when an answer waits.
  if (Wire.requestFrom(pins::kPn532Address, static_cast<uint8_t>(1)) != 1) return false;
  return Wire.read() == kReadyByte;
}

void Pn532::start() {
  error_ = "";
  cardReady_ = false;
  state_ = State::kStarting;
  send(pn532::kCmdGetFirmwareVersion, nullptr, 0, Step::kFirmware);
}

void Pn532::hardReset() {
  digitalWrite(pins::kPn532Reset, LOW);
  delay(10);
  digitalWrite(pins::kPn532Reset, HIGH);
  delay(60);  // oscillator start-up
  start();
}

void Pn532::stop() {
  if (state_ == State::kReady || state_ == State::kScanning) {
    // RFConfiguration item 0x01 (RF field) = 0: field off.  Fire and forget:
    // wait briefly for the ACK so the next command is not refused.
    const uint8_t fieldOff[] = {0x01, 0x00};
    if (send(pn532::kCmdRfConfiguration, fieldOff, sizeof(fieldOff), Step::kFieldOff)) {
      const uint32_t start = millis();
      while (millis() - start < 40 && !ready()) delay(2);
      uint8_t ack[7];
      if (Wire.requestFrom(pins::kPn532Address, static_cast<uint8_t>(sizeof(ack))) == sizeof(ack)) {
        for (uint8_t& b : ack) b = Wire.read();
      }
    }
  }
  state_ = State::kOff;
  step_ = Step::kNone;
  waitingAck_ = false;
}

bool Pn532::takeCard(pn532::TypeACard& card) {
  if (!cardReady_) return false;
  card = card_;
  cardReady_ = false;
  return true;
}

void Pn532::onResponse(const uint8_t* payload, size_t length) {
  switch (step_) {
    case Step::kFirmware: {
      if (!pn532::parseFirmware(payload, length, firmware_)) {
        fail("resposta de versão inválida");
        return;
      }
      // SAMConfiguration: normal mode, timeout 1 s, use the IRQ line.
      const uint8_t sam[] = {0x01, 0x14, 0x01};
      send(pn532::kCmdSamConfiguration, sam, sizeof(sam), Step::kSam);
      return;
    }
    case Step::kSam: {
      // RFConfiguration item 0x05 (MaxRetries): ATR 0xFF, PSL 0x01, passive
      // activation 0x10, so a scan without a card ends by itself.
      const uint8_t retries[] = {0x05, 0xFF, 0x01, 0x10};
      send(pn532::kCmdRfConfiguration, retries, sizeof(retries), Step::kRetries);
      return;
    }
    case Step::kRetries:
      state_ = State::kReady;
      step_ = Step::kNone;
      nextScanAt_ = millis();
      return;
    case Step::kList: {
      pn532::TypeACard card;
      const int found = pn532::parseTypeA(payload, length, card);
      ++scans_;
      if (found == 1) {
        card_ = card;
        cardReady_ = true;
      }
      state_ = State::kReady;
      step_ = Step::kNone;
      nextScanAt_ = millis() + kScanPauseMs;
      return;
    }
    default:
      step_ = Step::kNone;
      return;
  }
}

void Pn532::poll() {
  if (state_ == State::kOff || state_ == State::kError) return;
  const uint32_t now = millis();

  if (step_ == Step::kNone) {
    if (state_ == State::kReady && static_cast<int32_t>(now - nextScanAt_) >= 0) {
      // InListPassiveTarget: one target, 106 kbps type A.
      const uint8_t list[] = {0x01, 0x00};
      if (send(pn532::kCmdInListPassiveTarget, list, sizeof(list), Step::kList)) state_ = State::kScanning;
    }
    return;
  }

  if (waitingAck_) {
    if (!ready()) {
      if (now - sentAt_ > kAckTimeoutMs) fail("PN532 não confirmou o comando");
      return;
    }
    uint8_t ack[7];
    if (Wire.requestFrom(pins::kPn532Address, static_cast<uint8_t>(sizeof(ack))) != sizeof(ack)) {
      fail("falha ao ler a confirmação");
      return;
    }
    for (uint8_t& b : ack) b = Wire.read();
    if (!pn532::isAck(ack + 1, sizeof(ack) - 1)) {
      fail("PN532 recusou o comando");
      return;
    }
    waitingAck_ = false;
    sentAt_ = now;
    return;
  }

  if (!ready()) {
    if (now - sentAt_ > kResponseTimeoutMs) fail("PN532 não respondeu a tempo");
    return;
  }
  uint8_t buffer[pn532::kMaxFrame + 1];
  const uint8_t want = static_cast<uint8_t>(sizeof(buffer));
  const uint8_t got = Wire.requestFrom(pins::kPn532Address, want);
  for (uint8_t i = 0; i < got; ++i) buffer[i] = Wire.read();
  const uint8_t* payload = nullptr;
  size_t length = 0;
  if (got < 2 || !pn532::parseResponse(buffer + 1, got - 1, command_, payload, length)) {
    fail("resposta corrompida do PN532");
    return;
  }
  onResponse(payload, length);
}
