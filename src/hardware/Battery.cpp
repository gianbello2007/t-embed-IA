#include "hardware/Battery.h"

#include <Wire.h>

#include "BoardPins.h"

namespace {
// BQ27220 standard data commands (TI SLUUBD4, "Standard Commands").  Each is a
// little-endian 16-bit word read starting at the command code.
constexpr uint8_t kCmdTemperature = 0x06;         // 0.1 K
constexpr uint8_t kCmdVoltage = 0x08;             // mV
constexpr uint8_t kCmdCurrent = 0x0C;             // mA, signed
constexpr uint8_t kCmdRemainingCapacity = 0x10;   // mAh
constexpr uint8_t kCmdFullChargeCapacity = 0x12;  // mAh
constexpr uint8_t kCmdTimeToEmpty = 0x16;         // min
constexpr uint8_t kCmdTimeToFull = 0x18;          // min
constexpr uint8_t kCmdStateOfCharge = 0x2C;       // %
constexpr uint8_t kCmdStateOfHealth = 0x2E;       // %
constexpr uint8_t kCmdBatteryStatus = 0x0A;       // flags
constexpr uint8_t kCmdAverageCurrent = 0x14;      // mA, signed
constexpr uint8_t kCmdAveragePower = 0x24;        // mW, signed
constexpr uint8_t kCmdInternalTemperature = 0x28; // 0.1 K
constexpr uint8_t kCmdCycleCount = 0x2A;
constexpr uint8_t kCmdChargingVoltage = 0x30;     // mV
constexpr uint8_t kCmdChargingCurrent = 0x32;     // mA
constexpr uint8_t kCmdDesignCapacity = 0x3C;      // mAh

// BQ25896 REG0B: VBUS_STAT[7:5], CHRG_STAT[4:3], PG_STAT[2].
constexpr uint8_t kChargerStatusRegister = 0x0B;
constexpr uint8_t kChargerFaultRegister = 0x0C;
constexpr uint8_t kChargerPartRegister = 0x14;

bool readBytes(uint8_t address, uint8_t reg, uint8_t* out, uint8_t length) {
  Wire.beginTransmission(address);
  Wire.write(reg);
  if (Wire.endTransmission(false) != 0) {
    return false;
  }
  if (Wire.requestFrom(address, length) != length) {
    return false;
  }
  for (uint8_t i = 0; i < length; ++i) {
    out[i] = Wire.read();
  }
  return true;
}

bool readWord(uint8_t command, uint16_t& value) {
  uint8_t raw[2];
  if (!readBytes(pins::kBq27220Address, command, raw, 2)) {
    return false;
  }
  value = static_cast<uint16_t>(raw[0] | (raw[1] << 8));
  return true;
}
}  // namespace

void Battery::begin(bool gaugePresent, bool chargerPresent) {
  reading_ = {};
  reading_.gaugePresent = gaugePresent;
  reading_.chargerPresent = chargerPresent;
  poll();
  if (reading_.valid) {
    Serial.printf("Bateria: %u%%, %u mV, %d mA, %.1f C\n", reading_.percent,
                  reading_.millivolts, reading_.milliamps, reading_.temperatureC);
  } else {
    Serial.printf("Bateria: medidor %s\n", gaugePresent ? "nao respondeu" : "ausente");
  }
}

void Battery::tick() {
  if (millis() - lastPoll_ >= kPollMs) {
    poll();
  }
}

void Battery::poll() {
  lastPoll_ = millis();

  if (reading_.gaugePresent) {
    uint16_t temperature = 0, voltage = 0, current = 0, remaining = 0, full = 0;
    uint16_t toEmpty = 0, toFull = 0, soc = 0, soh = 0;
    const bool ok = readWord(kCmdTemperature, temperature) && readWord(kCmdVoltage, voltage) &&
                    readWord(kCmdCurrent, current) &&
                    readWord(kCmdRemainingCapacity, remaining) &&
                    readWord(kCmdFullChargeCapacity, full) &&
                    readWord(kCmdTimeToEmpty, toEmpty) && readWord(kCmdTimeToFull, toFull) &&
                    readWord(kCmdStateOfCharge, soc) && readWord(kCmdStateOfHealth, soh);
    reading_.valid = ok;
    if (ok) {
      reading_.temperatureC = temperature / 10.0f - 273.15f;
      reading_.millivolts = voltage;
      reading_.milliamps = static_cast<int16_t>(current);
      reading_.remainingMah = remaining;
      reading_.fullMah = full;
      reading_.minutesToEmpty = toEmpty;
      reading_.minutesToFull = toFull;
      reading_.percent = static_cast<uint8_t>(min<uint16_t>(soc, 100));
      reading_.healthPercent = static_cast<uint8_t>(min<uint16_t>(soh, 100));
      reading_.updatedAt = lastPoll_;
    }
  }

  if (reading_.chargerPresent) {
    uint8_t status = 0;
    if (readBytes(pins::kBq25896Address, kChargerStatusRegister, &status, 1)) {
      reading_.usbPower = (status & 0x04) != 0;
      switch ((status >> 3) & 0x03) {
        case 0:
          reading_.charge = Charge::kNotCharging;
          break;
        case 1:
          reading_.charge = Charge::kPreCharge;
          break;
        case 2:
          reading_.charge = Charge::kFastCharge;
          break;
        default:
          reading_.charge = Charge::kDone;
          break;
      }
    } else {
      reading_.charge = Charge::kUnknown;
    }
  }
}

bool Battery::readDetails(Details& out) {
  out = Details();
  poll();  // refresh the basic reading too
  if (reading_.gaugePresent) {
    uint16_t avgCurrent = 0, avgPower = 0, internal = 0;
    out.gaugeOk = readWord(kCmdBatteryStatus, out.flags) && readWord(kCmdAverageCurrent, avgCurrent) &&
                  readWord(kCmdAveragePower, avgPower) && readWord(kCmdInternalTemperature, internal) &&
                  readWord(kCmdCycleCount, out.cycleCount) && readWord(kCmdChargingVoltage, out.chargeMillivolts) &&
                  readWord(kCmdChargingCurrent, out.chargeMilliamps) && readWord(kCmdDesignCapacity, out.designMah);
    out.averageMilliamps = static_cast<int16_t>(avgCurrent);
    out.averageMilliwatts = static_cast<int16_t>(avgPower);
    out.internalTemperatureC = internal / 10.0f - 273.15f;
  }
  if (reading_.chargerPresent) {
    out.chargerOk = readBytes(pins::kBq25896Address, kChargerStatusRegister, &out.reg0b, 1) &&
                    readBytes(pins::kBq25896Address, kChargerFaultRegister, &out.reg0c, 1) &&
                    readBytes(pins::kBq25896Address, kChargerPartRegister, &out.reg14, 1);
  }
  return out.gaugeOk || out.chargerOk;
}

const Battery::Reading& Battery::reading() const {
  return reading_;
}

const char* Battery::chargeLabel(Charge charge) {
  switch (charge) {
    case Charge::kNotCharging:
      return "Sem carga";
    case Charge::kPreCharge:
      return "Pre-carga";
    case Charge::kFastCharge:
      return "Carregando";
    case Charge::kDone:
      return "Carga completa";
    case Charge::kUnknown:
      break;
  }
  return "Desconhecido";
}
