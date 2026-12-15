#include "core/DiagReport.h"

#include <stdarg.h>
#include <stdio.h>
#include <string.h>

namespace diag {
namespace {

constexpr char kCut[] = "\n[relatório cortado]\n";

class Writer {
 public:
  Writer(char* out, size_t capacity) : out_(out), capacity_(capacity) {
    if (capacity_ > 0) out_[0] = '\0';
  }

  void add(const char* format, ...) __attribute__((format(printf, 2, 3))) {
    if (full_ || capacity_ == 0) return;
    va_list args;
    va_start(args, format);
    const size_t room = capacity_ - length_;
    const int wrote = vsnprintf(out_ + length_, room, format, args);
    va_end(args);
    if (wrote < 0) return;
    if (static_cast<size_t>(wrote) >= room) {
      full_ = true;
      length_ = capacity_ - 1;
      markCut();
      return;
    }
    length_ += static_cast<size_t>(wrote);
  }

  size_t length() const { return length_; }

 private:
  void markCut() {
    const size_t cut = sizeof(kCut) - 1;
    if (capacity_ <= cut) return;  // too small even for the marker: keep what fits
    // Step back to a UTF-8 boundary so the marker never splits a character.
    size_t at = capacity_ - 1 - cut;
    while (at > 0 && (static_cast<unsigned char>(out_[at]) & 0xC0) == 0x80) --at;
    memcpy(out_ + at, kCut, cut + 1);
    length_ = at + cut;
  }

  char* out_;
  size_t capacity_;
  size_t length_{0};
  bool full_{false};
};

const char* yesNo(bool value) {
  return value ? "sim" : "não";
}

void frameMs(uint32_t us, char* out, size_t capacity) {
  snprintf(out, capacity, "%lu,%lu ms", static_cast<unsigned long>(us / 1000),
           static_cast<unsigned long>((us % 1000) / 100));
}

}  // namespace

void formatBytes(uint64_t bytes, char* out, size_t capacity) {
  if (capacity == 0) return;
  static const char* const kUnits[] = {"B", "KB", "MB", "GB", "TB"};
  uint8_t unit = 0;
  uint64_t whole = bytes;
  uint64_t tenths = 0;
  while (whole >= 1024 && unit < 4) {
    tenths = (whole % 1024) * 10 / 1024;
    whole /= 1024;
    ++unit;
  }
  if (unit == 0) {
    snprintf(out, capacity, "%llu B", static_cast<unsigned long long>(bytes));
  } else {
    snprintf(out, capacity, "%llu,%llu %s", static_cast<unsigned long long>(whole),
             static_cast<unsigned long long>(tenths), kUnits[unit]);
  }
}

size_t format(const Snapshot& s, char* out, size_t capacity) {
  Writer w(out, capacity);
  char a[24], b[24], c[24], d[24];

  w.add("T-Embed AI · relatório de diagnóstico\n");
  w.add("Firmware %s · %s rev %u · %lu MHz\n", s.firmware, s.chip, s.chipRevision,
        static_cast<unsigned long>(s.cpuMhz));
  health::formatDuration(s.uptimeS, a, sizeof(a));
  w.add("Gerado em %s · ligado há %s\n", s.clockValid ? s.stamp : "(relógio não ajustado)", a);
  w.add("Sem senhas, chaves de API, nomes de rede ou endereço MAC.\n");

  w.add("\n[Inicialização]\n");
  w.add("Último reinício: %s\n", health::resetLabel(s.boot.reason));
  w.add("Inicializações desde que ligou: %lu\n", static_cast<unsigned long>(s.boot.bootCount));
  w.add("Falhas seguidas: %u (modo de segurança a partir de %u)\n", s.boot.crashStreak,
        health::kSafeModeStreak);
  w.add("Modo de segurança: %s\n", s.boot.safeMode ? "ATIVO (Wi-Fi e recuperação de arquivos não iniciaram)" : "não");
  if (!s.boot.firstBoot) {
    health::formatDuration(s.boot.previousUptimeS, a, sizeof(a));
    formatBytes(s.boot.previousMinFreeInternal, b, sizeof(b));
    w.add("Sessão anterior: %s, última tela \"%s\", memória interna mínima %s\n", a,
          s.boot.previousApp[0] != '\0' ? s.boot.previousApp : "?", b);
  }

  w.add("\n[Memória]\n");
  formatBytes(s.freeInternal, a, sizeof(a));
  formatBytes(s.totalInternal, b, sizeof(b));
  formatBytes(s.minFreeInternal, c, sizeof(c));
  formatBytes(s.largestInternal, d, sizeof(d));
  w.add("Interna: %s livres de %s (mínimo %s, maior bloco %s) · %s\n", a, b, c, d,
        health::memoryLabel(health::classifyMemory(s.freeInternal, s.largestInternal)));
  if (s.totalPsram > 0) {
    formatBytes(s.freePsram, a, sizeof(a));
    formatBytes(s.totalPsram, b, sizeof(b));
    formatBytes(s.minFreePsram, c, sizeof(c));
    formatBytes(s.largestPsram, d, sizeof(d));
    w.add("PSRAM: %s livres de %s (mínimo %s, maior bloco %s)\n", a, b, c, d);
  } else {
    w.add("PSRAM: não encontrada\n");
  }
  if (s.taskCount > 0) {
    w.add("Pilha livre no pior momento:");
    for (uint8_t i = 0; i < s.taskCount && i < Snapshot::kMaxTasks; ++i) {
      const TaskStack& t = s.tasks[i];
      if (t.present) {
        w.add(" %s %lu B%s", t.name, static_cast<unsigned long>(t.freeBytes), i + 1 < s.taskCount ? " ·" : "");
      } else {
        w.add(" %s (parada)%s", t.name, i + 1 < s.taskCount ? " ·" : "");
      }
    }
    w.add("\n");
  }

  w.add("\n[Tela]\n");
  frameMs(s.averageFrameUs, a, sizeof(a));
  frameMs(s.worstFrameUs, b, sizeof(b));
  w.add("Estado: %s · quadros desenhados: %lu · média %s · pior %s\n", s.screen,
        static_cast<unsigned long>(s.frames), a, b);

  w.add("\n[MicroSD]\n");
  if (s.sdMounted) {
    formatBytes(s.sdFree, a, sizeof(a));
    formatBytes(s.sdTotal, b, sizeof(b));
    w.add("Montado · %s livres de %s\n", a, b);
  } else {
    w.add("Não montado: %s\n", s.sdError[0] != '\0' ? s.sdError : "sem detalhes");
  }

  w.add("\n[Energia]\n");
  if (!s.gaugePresent) {
    w.add("Medidor BQ27220 não encontrado\n");
  } else if (!s.batteryValid) {
    w.add("Medidor encontrado, última leitura falhou\n");
  } else {
    const int tenths = s.batteryTenthsC;
    w.add("Bateria %u%% · %u mV · %d mA · %s%d,%d °C\n", s.batteryPercent, s.batteryMillivolts,
          s.batteryMilliamps, tenths < 0 ? "-" : "", (tenths < 0 ? -tenths : tenths) / 10,
          (tenths < 0 ? -tenths : tenths) % 10);
  }
  w.add("Carga: %s · USB: %s · economia de energia: %s\n", s.charge[0] != '\0' ? s.charge : "?",
        yesNo(s.usbPower), yesNo(s.powerSave));

  w.add("\n[Rede e IA]\n");
  if (s.wifiConnected) {
    w.add("Wi-Fi: conectado · %ld dBm · IP %s · %u rede(s) salva(s)\n", static_cast<long>(s.wifiRssi),
          s.localIp, s.knownNetworks);
  } else {
    w.add("Wi-Fi: %s · %u rede(s) salva(s)\n", s.wifiState, s.knownNetworks);
  }
  if (s.wifiDrops > 0 || s.wifiLastReason[0] != '\0') {
    w.add("Wi-Fi: %u queda(s) desde o boot · último motivo: %s\n", static_cast<unsigned>(s.wifiDrops),
          s.wifiLastReason[0] != '\0' ? s.wifiLastReason : "nenhum");
  }
  if (s.wifiDetail[0] != '\0') w.add("%s", s.wifiDetail);
  w.add("IA: %s · chave Claude %s · chave Gemini %s\n", s.aiProvider, s.claudeKey ? "configurada" : "ausente",
        s.geminiKey ? "configurada" : "ausente");

  w.add("\n[Barramentos]\n");
  w.add("I²C: %u dispositivo(s) · PN532 %s · BQ27220 %s · BQ25896 %s\n", s.i2cDevices, s.pn532 ? "ok" : "—",
        s.bq27220 ? "ok" : "—", s.bq25896 ? "ok" : "—");
  w.add("CC1101: %s\n", s.cc1101 < 0 ? "não verificado" : s.cc1101 ? "respondeu e está em repouso (SPWD)"
                                                                   : "não respondeu");
  return w.length();
}

}  // namespace diag
