#pragma once

#include <Arduino.h>

// Read-only battery telemetry.
//
// BQ27220 (fuel gauge, 0x55): standard data commands only, no Control() or
// data-flash writes.  BQ25896 (charger, 0x6B): reads REG0B status only; no
// register is ever written, so the charger keeps its power-on/reference
// configuration (see docs/HARDWARE_AUDIT.md, 600 mA limit note).
class Battery {
 public:
  enum class Charge : uint8_t { kUnknown, kNotCharging, kPreCharge, kFastCharge, kDone };

  struct Reading {
    bool gaugePresent{false};
    bool chargerPresent{false};
    bool valid{false};             // last gauge read succeeded
    uint8_t percent{0};            // StateOfCharge, %
    uint16_t millivolts{0};        // Voltage, mV
    int16_t milliamps{0};          // Current, mA (negative = discharging)
    float temperatureC{0};         // Temperature
    uint16_t remainingMah{0};      // RemainingCapacity
    uint16_t fullMah{0};           // FullChargeCapacity
    uint16_t minutesToEmpty{0};    // TimeToEmpty, 0xFFFF = not available
    uint16_t minutesToFull{0};     // TimeToFull, 0xFFFF = not available
    uint8_t healthPercent{0};      // StateOfHealth
    bool usbPower{false};          // BQ25896 power good
    Charge charge{Charge::kUnknown};
    uint32_t updatedAt{0};
  };

  // Everything the Hardware Lab shows, read on demand (about 20 I2C reads).
  struct Details {
    bool gaugeOk{false};
    bool chargerOk{false};
    int16_t averageMilliamps{0};   // AverageCurrent
    int16_t averageMilliwatts{0};  // AveragePower
    uint16_t cycleCount{0};
    uint16_t designMah{0};
    uint16_t flags{0};             // BatteryStatus
    float internalTemperatureC{0};
    uint16_t chargeMillivolts{0};  // ChargingVoltage requested by the gauge
    uint16_t chargeMilliamps{0};   // ChargingCurrent requested by the gauge
    uint8_t reg0b{0};              // BQ25896 status
    uint8_t reg0c{0};              // BQ25896 faults (reading clears latched faults)
    uint8_t reg14{0};              // BQ25896 part number / revision
  };

  void begin(bool gaugePresent, bool chargerPresent);
  bool readDetails(Details& out);
  // Polls at most every kPollMs; cheap to call from the main loop.
  void tick();
  const Reading& reading() const;
  static const char* chargeLabel(Charge charge);

  static constexpr uint32_t kPollMs = 2000;
  static constexpr uint16_t kNotAvailable = 0xFFFF;

 private:
  void poll();
  Reading reading_;
  uint32_t lastPoll_{0};
};
