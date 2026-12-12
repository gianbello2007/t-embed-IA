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

  void begin(bool gaugePresent, bool chargerPresent);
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
