#include "apps/HardwareLabApp.h"

#include "hardware/Diagnostics.h"
#include "lab/PowerStatus.h"

namespace {
enum BatteryRow : uint8_t {
  kPercent,
  kVoltage,
  kCurrent,
  kAverageCurrent,
  kAveragePower,
  kTemperature,
  kGaugeTemperature,
  kCapacity,
  kDesign,
  kHealth,
  kCycles,
  kToEmpty,
  kToFull,
  kFlags,
  kRequested,
  kInput,
  kChargeState,
  kPowerGood,
  kVsys,
  kFaults,
  kChip,
  kBatteryRows
};
}  // namespace

void LabBatteryScreen::onEnter() {
  list_.reset(kBatteryRows);
  lastRead_ = 0;
  tick();
}

bool LabBatteryScreen::handle(const InputEvent& event) {
  return list_.handle(event);
}

void LabBatteryScreen::tick() {
  if (lastRead_ != 0 && millis() - lastRead_ < 1000) return;
  lastRead_ = millis();
  services_->battery->readDetails(details_);
  invalidate();
}

void LabBatteryScreen::draw(Gfx& gfx) {
  const Battery::Reading& b = services_->battery->reading();
  const Battery::Details& d = details_;
  const I2cDiagnostics& i2c = services_->diagnostics->i2c();
  list_.draw(gfx, theme::kContentTop + 2, theme::kContentHeight - 2, [&](uint16_t i, char* s, size_t n) {
    ListRow r;
    s[0] = '\0';
    const bool gauge = b.valid;
    const bool charger = d.chargerOk;
    const power::ChargerStatus cs = power::decodeReg0B(d.reg0b);
    switch (i) {
      case kPercent:
        r.title = "Carga (BQ27220)";
        if (gauge) snprintf(s, n, "%u%%", b.percent);
        break;
      case kVoltage:
        r.title = "Tensão";
        if (gauge) snprintf(s, n, "%.3f V", b.millivolts / 1000.0f);
        break;
      case kCurrent:
        r.title = "Corrente agora";
        if (gauge) snprintf(s, n, "%+d mA", b.milliamps);
        break;
      case kAverageCurrent:
        r.title = "Corrente média";
        if (d.gaugeOk) snprintf(s, n, "%+d mA", d.averageMilliamps);
        break;
      case kAveragePower:
        r.title = "Potência média";
        if (d.gaugeOk) snprintf(s, n, "%+d mW", d.averageMilliwatts);
        break;
      case kTemperature:
        r.title = "Temperatura da bateria";
        if (gauge) snprintf(s, n, "%.1f °C", b.temperatureC);
        break;
      case kGaugeTemperature:
        r.title = "Temperatura do medidor";
        if (d.gaugeOk) snprintf(s, n, "%.1f °C", d.internalTemperatureC);
        break;
      case kCapacity:
        r.title = "Capacidade restante";
        if (gauge) snprintf(s, n, "%u / %u mAh", b.remainingMah, b.fullMah);
        break;
      case kDesign:
        r.title = "Capacidade de projeto";
        if (d.gaugeOk) snprintf(s, n, "%u mAh", d.designMah);
        break;
      case kHealth:
        r.title = "Saúde";
        if (gauge) snprintf(s, n, "%u%%", b.healthPercent);
        break;
      case kCycles:
        r.title = "Ciclos de carga";
        if (d.gaugeOk) snprintf(s, n, "%u", d.cycleCount);
        break;
      case kToEmpty:
        r.title = "Tempo até vazia";
        if (gauge) power::formatMinutes(b.minutesToEmpty, s, n);
        break;
      case kToFull:
        r.title = "Tempo até cheia";
        if (gauge) power::formatMinutes(b.minutesToFull, s, n);
        break;
      case kFlags:
        r.title = "Estado do medidor";
        if (d.gaugeOk) power::describeGaugeFlags(d.flags, s, n);
        break;
      case kRequested:
        r.title = "Carga pedida pelo medidor";
        if (d.gaugeOk) snprintf(s, n, "%.2f V · %u mA", d.chargeMillivolts / 1000.0f, d.chargeMilliamps);
        break;
      case kInput:
        r.title = "Entrada (BQ25896)";
        if (charger) snprintf(s, n, "%s", cs.input);
        break;
      case kChargeState:
        r.title = "Estado da carga";
        if (charger) snprintf(s, n, "%s", cs.charge);
        break;
      case kPowerGood:
        r.title = "Alimentação de entrada";
        if (charger) snprintf(s, n, "%s", cs.powerGood ? "boa" : "ausente ou fraca");
        break;
      case kVsys:
        r.title = "Sistema (VSYS)";
        if (charger) snprintf(s, n, "%s", cs.vsysRegulation ? "bateria abaixo do mínimo" : "normal");
        if (charger && cs.vsysRegulation) r.detailColor = theme::kWarning;
        break;
      case kFaults:
        r.title = "Falhas do carregador";
        if (charger) {
          power::describeFaults(d.reg0c, s, n);
          if (d.reg0c != 0) r.detailColor = theme::kError;
        }
        break;
      case kChip:
        r.title = "Carregador";
        if (charger) {
          snprintf(s, n, "%s rev %u", power::isBq25896(d.reg14) ? "BQ25896" : "chip diferente",
                   power::chargerRevision(d.reg14));
        }
        break;
    }
    if (s[0] == '\0') {
      const bool isCharger = i >= kInput;
      snprintf(s, n, "%s", isCharger ? (i2c.bq25896 ? "sem leitura" : "ausente") : (i2c.bq27220 ? "sem leitura" : "ausente"));
      r.detailColor = theme::kTextFaint;
    }
    r.detail = s;
    return r;
  });
}
