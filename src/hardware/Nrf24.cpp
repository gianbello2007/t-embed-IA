#include "hardware/Nrf24.h"

#include "BoardPins.h"
#include "hardware/SpiBus.h"

namespace {
const SPISettings kSettings(4000000, MSBFIRST, SPI_MODE0);
constexpr uint8_t kReadRegister = 0x00;
constexpr uint8_t kWriteRegister = 0x20;
constexpr uint8_t kNop = 0xFF;

constexpr uint8_t kConfig = 0x00;
constexpr uint8_t kSetupAw = 0x03;
constexpr uint8_t kSetupRetr = 0x04;
constexpr uint8_t kRfChannel = 0x05;
constexpr uint8_t kRfSetup = 0x06;
constexpr uint8_t kFifoStatus = 0x17;
constexpr uint8_t kPowerUp = 0x02;
}  // namespace

void Nrf24::begin(SPIClass& spi, SpiBus& bus) {
  spi_ = &spi;
  bus_ = &bus;
}

uint8_t Nrf24::command(uint8_t cmd, uint8_t value, uint8_t* status) {
  spi_->beginTransaction(kSettings);
  digitalWrite(pins::kNrf24Cs, LOW);
  const uint8_t s = spi_->transfer(cmd);
  const uint8_t v = spi_->transfer(value);
  digitalWrite(pins::kNrf24Cs, HIGH);
  spi_->endTransaction();
  if (status != nullptr) *status = s;
  return v;
}

uint8_t Nrf24::readRegister(uint8_t reg, uint8_t* status) {
  return command(static_cast<uint8_t>(kReadRegister | (reg & 0x1F)), kNop, status);
}

void Nrf24::writeRegister(uint8_t reg, uint8_t value) {
  // Only configuration registers 0x00..0x1D; never the payload commands.
  if (reg > 0x1D) return;
  command(static_cast<uint8_t>(kWriteRegister | reg), value, nullptr);
}

radio::Nrf24Probe Nrf24::probe() {
  radio::Nrf24Probe p;
  error_ = "";
  if (spi_ == nullptr || bus_ == nullptr) {
    error_ = "driver não iniciado";
    return p;
  }
  if (!bus_->lock(pdMS_TO_TICKS(200))) {
    error_ = "barramento SPI ocupado";
    return p;
  }
  // CE low: the module stays in power-down/standby, it cannot transmit.
  pinMode(pins::kNrf24Ce, OUTPUT);
  digitalWrite(pins::kNrf24Ce, LOW);
  pinMode(pins::kNrf24Cs, OUTPUT);
  digitalWrite(pins::kNrf24Cs, HIGH);
  delay(5);  // power-on reset is 100 ms after supply; the rail has been up since boot

  p.config = readRegister(kConfig, &p.status);
  p.setupAw = readRegister(kSetupAw);
  p.rfChannel = readRegister(kRfChannel);
  p.rfSetup = readRegister(kRfSetup);
  p.fifoStatus = readRegister(kFifoStatus);

  // Round trip on SETUP_RETR (all 8 bits writable), then restore it.
  const uint8_t saved = readRegister(kSetupRetr);
  writeRegister(kSetupRetr, 0x5A);
  const uint8_t test = readRegister(kSetupRetr);
  writeRegister(kSetupRetr, 0xA5);
  const uint8_t test2 = readRegister(kSetupRetr);
  writeRegister(kSetupRetr, saved);
  p.roundTrip = test == 0x5A && test2 == 0xA5;

  // Initialization: PWR_UP to standby-I (CE low), read back, power down.
  if (p.roundTrip) {
    writeRegister(kConfig, static_cast<uint8_t>(p.config | kPowerUp));
    delay(3);  // Tpd2stby 1.5 ms
    p.powerUp = (readRegister(kConfig) & kPowerUp) != 0;
    writeRegister(kConfig, static_cast<uint8_t>(p.config & ~kPowerUp));
  }
  bus_->unlock();
  return p;
}
