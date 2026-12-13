#include "hardware/Cc1101.h"

#include "BoardPins.h"
#include "hardware/SpiBus.h"
#include "lab/RadioMath.h"

namespace {
const SPISettings kSettings(4000000, MSBFIRST, SPI_MODE0);
constexpr uint8_t kReadSingle = 0x80;
constexpr uint8_t kReadBurst = 0xC0;  // status registers need the burst bit

// Status registers.
constexpr uint8_t kPartnum = 0x30;
constexpr uint8_t kVersion = 0x31;
constexpr uint8_t kRssi = 0x34;
constexpr uint8_t kMarcState = 0x35;

// Receive-only configuration for measuring the RF level: ASK/OOK,
// asynchronous serial mode (no FIFO), 203 kHz channel filter, automatic
// calibration when leaving IDLE, GDO pins high impedance.  Values from the
// datasheet and SmartRF Studio's recommendations for 26 MHz crystals.
struct Reg {
  uint8_t address;
  uint8_t value;
};
constexpr Reg kReceiveConfig[] = {
    {0x00, 0x2E},  // IOCFG2: high impedance
    {0x02, 0x2E},  // IOCFG0: high impedance
    {0x08, 0x32},  // PKTCTRL0: asynchronous serial, infinite length
    {0x0B, 0x06},  // FSCTRL1: IF 152 kHz
    {0x0C, 0x00},  // FSCTRL0
    {0x10, 0x87},  // MDMCFG4: channel BW 203 kHz
    {0x11, 0x32},  // MDMCFG3
    {0x12, 0x30},  // MDMCFG2: ASK/OOK, no sync word
    {0x18, 0x18},  // MCSM0: calibrate IDLE -> RX
    {0x19, 0x16},  // FOCCFG
    {0x1B, 0x03},  // AGCCTRL2
    {0x1C, 0x00},  // AGCCTRL1
    {0x1D, 0x91},  // AGCCTRL0
    {0x21, 0x56},  // FREND1 (RX front end)
    {0x23, 0xE9},  // FSCAL3
    {0x24, 0x2A},  // FSCAL2
    {0x25, 0x00},  // FSCAL1
    {0x26, 0x1F},  // FSCAL0
    {0x2C, 0x81},  // TEST2
    {0x2D, 0x35},  // TEST1
    {0x2E, 0x09},  // TEST0
};
constexpr uint8_t kFreq2 = 0x0D, kFreq1 = 0x0E, kFreq0 = 0x0F;

class BusLock {
 public:
  explicit BusLock(SpiBus* bus) : bus_(bus) { ok_ = bus_ != nullptr && bus_->lock(pdMS_TO_TICKS(200)); }
  ~BusLock() {
    if (ok_) bus_->unlock();
  }
  bool ok() const { return ok_; }

 private:
  SpiBus* bus_;
  bool ok_{false};
};
}  // namespace

void Cc1101::begin(SPIClass& spi, SpiBus& bus) {
  spi_ = &spi;
  bus_ = &bus;
  pinMode(pins::kCc1101Cs, OUTPUT);
  digitalWrite(pins::kCc1101Cs, HIGH);
  pinMode(pins::kCc1101Sw1, OUTPUT);
  pinMode(pins::kCc1101Sw0, OUTPUT);
  setBand(1);
}

void Cc1101::setBand(size_t band) {
  const radio::Band& b = radio::cc1101Band(band);
  digitalWrite(pins::kCc1101Sw1, b.sw1 ? HIGH : LOW);
  digitalWrite(pins::kCc1101Sw0, b.sw0 ? HIGH : LOW);
}

bool Cc1101::select() {
  spi_->beginTransaction(kSettings);
  digitalWrite(pins::kCc1101Cs, LOW);
  // The chip pulls SO low when its crystal runs and it is ready.
  const uint32_t start = micros();
  while (digitalRead(pins::kSpiMiso) == HIGH) {
    if (micros() - start > 2000) {
      deselect();
      return false;
    }
  }
  return true;
}

void Cc1101::deselect() {
  digitalWrite(pins::kCc1101Cs, HIGH);
  spi_->endTransaction();
}

uint8_t Cc1101::strobe(Strobe command) {
  if (!select()) return 0xFF;
  const uint8_t status = spi_->transfer(command);
  deselect();
  return status;
}

uint8_t Cc1101::readStatus(uint8_t address) {
  if (!select()) return 0xFF;
  spi_->transfer(address | kReadBurst);
  const uint8_t value = spi_->transfer(0x00);
  deselect();
  return value;
}

void Cc1101::writeRegister(uint8_t address, uint8_t value) {
  if (address >= 0x30) return;  // configuration registers only (no PATABLE, no FIFO)
  if (!select()) return;
  spi_->transfer(address);
  spi_->transfer(value);
  deselect();
}

bool Cc1101::resetLocked() {
  // Manual power-on reset (datasheet 19.1.2): strobe CS, wait, then SRES.
  digitalWrite(pins::kCc1101Cs, LOW);
  delayMicroseconds(10);
  digitalWrite(pins::kCc1101Cs, HIGH);
  delayMicroseconds(45);
  if (!select()) return false;
  spi_->transfer(kSres);
  // SO goes low again when the reset is done.
  const uint32_t start = micros();
  while (digitalRead(pins::kSpiMiso) == HIGH) {
    if (micros() - start > 5000) {
      deselect();
      return false;
    }
  }
  deselect();
  return true;
}

Cc1101::Info Cc1101::probe() {
  Info info;
  error_ = "";
  receiving_ = false;
  if (spi_ == nullptr) {
    error_ = "driver não iniciado";
    return info;
  }
  BusLock lock(bus_);
  if (!lock.ok()) {
    error_ = "barramento SPI ocupado";
    return info;
  }
  if (!resetLocked()) {
    error_ = "sem resposta (o chip não liberou o MISO)";
    return info;
  }
  info.partnum = readStatus(kPartnum);
  info.version = readStatus(kVersion);
  info.marcState = readStatus(kMarcState) & 0x1F;
  info.responded = radio::cc1101Plausible(info.partnum, info.version);
  if (!info.responded) error_ = "identificação inesperada";
  return info;
}

bool Cc1101::startReceiving(size_t band) {
  error_ = "";
  if (spi_ == nullptr) return false;
  BusLock lock(bus_);
  if (!lock.ok()) {
    error_ = "barramento SPI ocupado";
    return false;
  }
  if (!resetLocked()) {
    error_ = "sem resposta do CC1101";
    return false;
  }
  for (const Reg& r : kReceiveConfig) writeRegister(r.address, r.value);
  const uint32_t word = radio::cc1101FrequencyWord(radio::cc1101Band(band).hz);
  writeRegister(kFreq2, static_cast<uint8_t>(word >> 16));
  writeRegister(kFreq1, static_cast<uint8_t>(word >> 8));
  writeRegister(kFreq0, static_cast<uint8_t>(word));
  setBand(band);
  strobe(kSidle);
  strobe(kSfrx);
  strobe(kSrx);  // calibrates first (MCSM0), then receives
  receiving_ = true;
  return true;
}

bool Cc1101::readRssi(float& dbm, uint8_t& marcState) {
  if (!receiving_ || spi_ == nullptr) return false;
  BusLock lock(bus_);
  if (!lock.ok()) return false;
  marcState = readStatus(kMarcState) & 0x1F;
  const uint8_t raw = readStatus(kRssi);
  dbm = radio::cc1101RssiDbm(raw);
  if (marcState == 0x11) {  // RX overflow cannot happen without a FIFO, but recover anyway
    strobe(kSidle);
    strobe(kSfrx);
    strobe(kSrx);
  }
  return true;
}

bool Cc1101::powerDown() {
  if (spi_ == nullptr) return false;
  BusLock lock(bus_);
  if (!lock.ok()) return false;
  receiving_ = false;
  if (!resetLocked()) return false;  // absent or not powered: nothing to put to sleep
  const uint8_t partnum = readStatus(kPartnum);
  const uint8_t version = readStatus(kVersion);
  strobe(kSpwd);  // valid from IDLE, where SRES leaves the chip
  return radio::cc1101Plausible(partnum, version);
}

void Cc1101::sleep() {
  if (spi_ == nullptr) return;
  BusLock lock(bus_);
  if (!lock.ok()) return;
  strobe(kSidle);
  strobe(kSpwd);
  receiving_ = false;
}
