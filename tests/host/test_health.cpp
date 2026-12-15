// Host tests: stability and power policy (boot record and safe mode, memory
// levels, log rotation, screen stages, CPU clock) and the diagnostic report.
#include <cstdio>
#include <cstring>
#include <string>

#include "core/DiagReport.h"
#include "core/HealthPolicy.h"
#include "core/PowerPolicy.h"

static int failures = 0;
#define CHECK(cond)                                                           \
  do {                                                                        \
    if (!(cond)) {                                                            \
      std::fprintf(stderr, "%s:%d: falhou: %s\n", __FILE__, __LINE__, #cond); \
      ++failures;                                                             \
    }                                                                         \
  } while (0)

using health::BootRecord;
using health::BootReport;
using health::ResetKind;

// ------------------------------------------------------------ boot record

static void testGarbageRecord() {
  // RTC RAM after power-on holds random bytes: never trust them.
  BootRecord record;
  std::memset(&record, 0xA5, sizeof(record));
  CHECK(!health::valid(record));
  BootReport r = health::onBoot(record, ResetKind::kPanic);
  CHECK(r.firstBoot);
  CHECK(r.crashed);
  CHECK(r.crashStreak == 1);
  CHECK(!r.safeMode);
  CHECK(r.bootCount == 1);
  CHECK(health::valid(record));

  // A record that only looks valid (right magic, wrong checksum).
  std::memset(&record, 0, sizeof(record));
  record.magic = health::kRecordMagic;
  record.crashStreak = 9;
  CHECK(!health::valid(record));
  r = health::onBoot(record, ResetKind::kWatchdog);
  CHECK(r.firstBoot && r.crashStreak == 1);

  // Missing terminator in the app name.
  std::memset(&record, 0, sizeof(record));
  std::memset(record.lastApp, 'x', sizeof(record.lastApp));
  health::seal(record);
  CHECK(!health::valid(record));
}

static void testPowerOnIgnoresRecord() {
  BootRecord record{};
  health::onBoot(record, ResetKind::kPanic);
  health::onBoot(record, ResetKind::kPanic);
  // Power-on: whatever survived is stale.
  const BootReport r = health::onBoot(record, ResetKind::kPowerOn);
  CHECK(r.firstBoot);
  CHECK(!r.crashed);
  CHECK(r.crashStreak == 0);
  CHECK(r.bootCount == 1);
}

static void testSafeModeAfterThreeCrashes() {
  BootRecord record{};
  BootReport r = health::onBoot(record, ResetKind::kPowerOn);
  CHECK(!r.safeMode);
  health::heartbeat(record, 5, "Início", 150000);

  r = health::onBoot(record, ResetKind::kPanic);
  CHECK(!r.firstBoot);
  CHECK(r.crashed && r.crashStreak == 1 && !r.safeMode);
  CHECK(r.previousUptimeS == 5);
  CHECK(std::strcmp(r.previousApp, "Início") == 0);
  CHECK(r.previousMinFreeInternal == 150000);
  CHECK(r.bootCount == 2);

  health::heartbeat(record, 12, "Chat", 90000);
  r = health::onBoot(record, ResetKind::kWatchdog);
  CHECK(r.crashStreak == 2 && !r.safeMode);
  CHECK(std::strcmp(r.previousApp, "Chat") == 0);

  health::heartbeat(record, 3, "Início", 120000);
  r = health::onBoot(record, ResetKind::kBrownout);
  CHECK(r.crashStreak == 3);
  CHECK(r.safeMode);
  CHECK(r.bootCount == 4);

  // Still crashing in safe mode: stays in safe mode.
  r = health::onBoot(record, ResetKind::kPanic);
  CHECK(r.safeMode && r.crashStreak == 4);

  // "Reiniciar" (software reset) leaves safe mode.
  r = health::onBoot(record, ResetKind::kSoftware);
  CHECK(!r.crashed && !r.safeMode && r.crashStreak == 0);
}

static void testStableSessionClearsStreak() {
  BootRecord record{};
  health::onBoot(record, ResetKind::kPowerOn);
  health::onBoot(record, ResetKind::kPanic);
  health::onBoot(record, ResetKind::kPanic);
  CHECK(record.crashStreak == 2);
  // This session runs past kStableAfterS.
  health::heartbeat(record, health::kStableAfterS - 1, "Início", 100000);
  CHECK(record.crashStreak == 2);
  health::heartbeat(record, health::kStableAfterS, "Arquivos", 100000);
  CHECK(record.crashStreak == 0);
  CHECK(record.stable == 1);
  // A crash an hour later counts as the first.
  health::heartbeat(record, 3600, "Arquivos", 80000);
  const BootReport r = health::onBoot(record, ResetKind::kPanic);
  CHECK(r.crashStreak == 1 && !r.safeMode);
  CHECK(r.previousUptimeS == 3600);
  CHECK(r.previousMinFreeInternal == 80000);  // lowest of the session
}

static void testHeartbeatKeepsMinimumAndTruncates() {
  BootRecord record{};
  health::onBoot(record, ResetKind::kPowerOn);
  health::heartbeat(record, 1, "A", 50000);
  health::heartbeat(record, 2, "A", 70000);
  CHECK(record.lastMinFreeInternal == 50000);
  health::heartbeat(record, 3, "Um nome de tela comprido demais para caber", 40000);
  CHECK(record.lastMinFreeInternal == 40000);
  CHECK(std::strlen(record.lastApp) == health::kAppNameMax - 1);
  CHECK(health::valid(record));
  health::heartbeat(record, 4, nullptr, 40000);
  CHECK(record.lastApp[0] == '\0');
  CHECK(health::valid(record));
}

static void testResetLabels() {
  CHECK(health::isCrash(ResetKind::kPanic));
  CHECK(health::isCrash(ResetKind::kWatchdog));
  CHECK(health::isCrash(ResetKind::kBrownout));
  CHECK(!health::isCrash(ResetKind::kSoftware));
  CHECK(!health::isCrash(ResetKind::kExternal));
  CHECK(!health::isCrash(ResetKind::kPowerOn));
  CHECK(!health::isCrash(ResetKind::kUsb));
  CHECK(!health::isCrash(ResetKind::kUnknown));
  CHECK(std::strcmp(health::resetLabel(ResetKind::kWatchdog), "travamento (watchdog)") == 0);
  CHECK(std::strcmp(health::resetLabel(ResetKind::kUnknown), "desconhecido") == 0);
}

// ------------------------------------------------------- memory and logs

static void testMemoryLevels() {
  using health::MemoryLevel;
  CHECK(health::classifyMemory(120000, 60000) == MemoryLevel::kOk);
  CHECK(health::classifyMemory(20000, 60000) == MemoryLevel::kLow);
  CHECK(health::classifyMemory(120000, 8000) == MemoryLevel::kLow);  // fragmented
  CHECK(health::classifyMemory(10000, 9000) == MemoryLevel::kCritical);
  CHECK(health::classifyMemory(120000, 3000) == MemoryLevel::kCritical);
  CHECK(health::classifyMemory(health::kLowFreeBytes, health::kLowBlockBytes) == MemoryLevel::kOk);
  CHECK(std::strcmp(health::memoryLabel(MemoryLevel::kCritical), "crítica") == 0);
}

static void testLogRotation() {
  CHECK(!health::shouldRotateLog(0, 500, 1000));  // empty log never rotates
  CHECK(!health::shouldRotateLog(400, 600, 1000));
  CHECK(health::shouldRotateLog(401, 600, 1000));
  CHECK(health::shouldRotateLog(0xFFFFFFF0u, 0x20, 0xFFFFFFFFu));  // no overflow
}

static void testDuration() {
  char text[24];
  health::formatDuration(42, text, sizeof(text));
  CHECK(std::strcmp(text, "42 s") == 0);
  health::formatDuration(185, text, sizeof(text));
  CHECK(std::strcmp(text, "3 min 05 s") == 0);
  health::formatDuration(3720, text, sizeof(text));
  CHECK(std::strcmp(text, "1 h 02 min") == 0);
  char tiny[4];
  health::formatDuration(3720, tiny, sizeof(tiny));
  CHECK(std::strlen(tiny) == 3);
}

// ---------------------------------------------------------------- power

static void testScreenStages() {
  using power::Screen;
  CHECK(power::screenFor(0, 60, 300) == Screen::kOn);
  CHECK(power::screenFor(59999, 60, 300) == Screen::kOn);
  CHECK(power::screenFor(60000, 60, 300) == Screen::kDimmed);
  CHECK(power::screenFor(299999, 60, 300) == Screen::kDimmed);
  CHECK(power::screenFor(300000, 60, 300) == Screen::kOff);
  // Dimming disabled: on until off.
  CHECK(power::screenFor(200000, 0, 300) == Screen::kOn);
  CHECK(power::screenFor(300000, 0, 300) == Screen::kOff);
  // Turning off disabled: dims forever.
  CHECK(power::screenFor(86400000, 60, 0) == Screen::kDimmed);
  // Both disabled.
  CHECK(power::screenFor(86400000, 0, 0) == Screen::kOn);
  // "Off" before "dim": straight off.
  CHECK(power::screenFor(60000, 120, 60) == Screen::kOff);
  CHECK(power::screenFor(59000, 120, 60) == Screen::kOn);
  // Large values do not overflow (30 min).
  CHECK(power::screenFor(1800000, 300, 1800) == Screen::kOff);
}

static void testCpuClock() {
  using power::Screen;
  CHECK(power::cpuMhzFor(Screen::kOn, true) == 240);
  CHECK(power::cpuMhzFor(Screen::kDimmed, true) == 240);
  CHECK(power::cpuMhzFor(Screen::kOff, true) == 80);
  CHECK(power::cpuMhzFor(Screen::kOff, false) == 240);
}

static void testOptions() {
  CHECK(power::nextOption(power::kDimOptions, power::kDimOptionCount, 60) == 120);
  CHECK(power::nextOption(power::kDimOptions, power::kDimOptionCount, 0) == 15);  // wraps
  CHECK(power::nextOption(power::kDimOptions, power::kDimOptionCount, 77) == 15);  // unknown
  CHECK(power::nextOption(power::kOffOptions, power::kOffOptionCount, 1800) == 0);
  CHECK(power::nextOption(power::kOffOptions, power::kOffOptionCount, 300) == 600);
}

// --------------------------------------------------------------- report

static diag::Snapshot sampleSnapshot() {
  diag::Snapshot s;
  s.firmware = "1.0.0-rc.1";
  s.chip = "ESP32-S3";
  s.chipRevision = 2;
  s.cpuMhz = 240;
  s.uptimeS = 725;
  s.clockValid = true;
  s.stamp = "2026-12-13 14:05";
  s.boot.reason = ResetKind::kPanic;
  s.boot.firstBoot = false;
  s.boot.crashed = true;
  s.boot.crashStreak = 1;
  s.boot.bootCount = 3;
  s.boot.previousUptimeS = 130;
  s.boot.previousMinFreeInternal = 31 * 1024;
  std::strcpy(s.boot.previousApp, "Chat");
  s.freeInternal = 120 * 1024;
  s.minFreeInternal = 85 * 1024;
  s.largestInternal = 64 * 1024;
  s.totalInternal = 320 * 1024;
  s.freePsram = 7800u * 1024;
  s.minFreePsram = 7100u * 1024;
  s.largestPsram = 7000u * 1024;
  s.totalPsram = 8192u * 1024;
  s.tasks[0] = {"loopTask", true, 3120};
  s.tasks[1] = {"ai", true, 5400};
  s.tasks[2] = {"script", false, 0};
  s.taskCount = 3;
  s.screen = "ligada";
  s.frames = 1234;
  s.averageFrameUs = 14250;
  s.worstFrameUs = 38000;
  s.sdMounted = true;
  s.sdTotal = 32ULL * 1024 * 1024 * 1024;
  s.sdFree = 30ULL * 1024 * 1024 * 1024;
  s.gaugePresent = true;
  s.batteryValid = true;
  s.batteryPercent = 87;
  s.batteryMillivolts = 4012;
  s.batteryMilliamps = -183;
  s.batteryTenthsC = 296;
  s.charge = "descarregando";
  s.powerSave = true;
  s.wifiState = "conectado";
  s.wifiConnected = true;
  s.wifiRssi = -61;
  s.localIp = "192.168.0.42";
  s.knownNetworks = 2;
  s.aiProvider = "Claude";
  s.claudeKey = true;
  s.i2cDevices = 3;
  s.pn532 = true;
  s.bq27220 = true;
  s.bq25896 = true;
  s.cc1101 = 1;
  return s;
}

static bool contains(const std::string& text, const char* needle) {
  return text.find(needle) != std::string::npos;
}

static void testReportContents() {
  const diag::Snapshot s = sampleSnapshot();
  char buffer[4096];
  const size_t length = diag::format(s, buffer, sizeof(buffer));
  const std::string text(buffer);
  CHECK(length == text.size());
  CHECK(contains(text, "Firmware 1.0.0-rc.1 · ESP32-S3 rev 2 · 240 MHz"));
  CHECK(contains(text, "Gerado em 2026-12-13 14:05 · ligado há 12 min 05 s"));
  CHECK(contains(text, "Último reinício: falha (pânico)"));
  CHECK(contains(text, "Falhas seguidas: 1 (modo de segurança a partir de 3)"));
  CHECK(contains(text, "Modo de segurança: não"));
  CHECK(contains(text, "Sessão anterior: 2 min 10 s, última tela \"Chat\", memória interna mínima 31,0 KB"));
  CHECK(contains(text, "Interna: 120,0 KB livres de 320,0 KB (mínimo 85,0 KB, maior bloco 64,0 KB) · normal"));
  CHECK(contains(text, "PSRAM: 7,6 MB livres de 8,0 MB"));
  CHECK(contains(text, "loopTask 3120 B · ai 5400 B · script (parada)"));
  CHECK(contains(text, "média 14,2 ms · pior 38,0 ms"));
  CHECK(contains(text, "Montado · 30,0 GB livres de 32,0 GB"));
  CHECK(contains(text, "Bateria 87% · 4012 mV · -183 mA · 29,6 °C"));
  CHECK(contains(text, "economia de energia: sim"));
  CHECK(contains(text, "Wi-Fi: conectado · -61 dBm · IP 192.168.0.42 · 2 rede(s) salva(s)"));
  CHECK(!contains(text, "queda(s) desde o boot"));  // nothing to report
  CHECK(contains(text, "chave Claude configurada · chave Gemini ausente"));
  CHECK(contains(text, "CC1101: respondeu e está em repouso (SPWD)"));
  CHECK(!contains(text, "[relatório cortado]"));
  CHECK(buffer[length] == '\0');
}

static void testReportVariants() {
  diag::Snapshot s = sampleSnapshot();
  s.boot.firstBoot = true;
  s.boot.safeMode = true;
  s.clockValid = false;
  s.totalPsram = 0;
  s.sdMounted = false;
  s.sdError = "cartão não encontrado";
  s.batteryValid = false;
  s.wifiConnected = false;
  s.wifiState = "desligado";
  s.batteryTenthsC = -45;
  s.cc1101 = 0;
  char buffer[4096];
  diag::format(s, buffer, sizeof(buffer));
  const std::string text(buffer);
  CHECK(contains(text, "(relógio não ajustado)"));
  CHECK(contains(text, "Modo de segurança: ATIVO"));
  CHECK(!contains(text, "Sessão anterior"));
  CHECK(contains(text, "PSRAM: não encontrada"));
  CHECK(contains(text, "Não montado: cartão não encontrado"));
  CHECK(contains(text, "última leitura falhou"));
  CHECK(contains(text, "Wi-Fi: desligado · 2 rede(s) salva(s)"));
  CHECK(contains(text, "CC1101: não respondeu"));

  s.wifiDrops = 3;
  s.wifiLastReason = "sinal do roteador perdido";
  diag::format(s, buffer, sizeof(buffer));
  CHECK(contains(std::string(buffer), "Wi-Fi: 3 queda(s) desde o boot · último motivo: sinal do roteador perdido"));
  s.wifiDrops = 0;
  s.wifiLastReason = "";
  s.wifiDetail = "Busca: 14 rede(s) em 7,2 s\nRede salva: não apareceu na busca\n";
  diag::format(s, buffer, sizeof(buffer));
  CHECK(contains(std::string(buffer), "Busca: 14 rede(s) em 7,2 s\nRede salva: não apareceu na busca\nIA:"));
  s.wifiDetail = "";

  s.batteryValid = true;
  diag::format(s, buffer, sizeof(buffer));
  CHECK(contains(std::string(buffer), "-4,5 °C"));
  s.gaugePresent = false;
  diag::format(s, buffer, sizeof(buffer));
  CHECK(contains(std::string(buffer), "Medidor BQ27220 não encontrado"));
}

static void testReportTruncation() {
  const diag::Snapshot s = sampleSnapshot();
  char full[4096];
  const size_t fullLength = diag::format(s, full, sizeof(full));
  // Every capacity up to the full size: never overflows (ASan), always
  // terminated, marked when cut, never splits a UTF-8 character.
  for (size_t capacity = 1; capacity <= fullLength + 1; capacity += 7) {
    std::string storage(capacity + 16, '#');
    char* out = &storage[0];
    const size_t length = diag::format(s, out, capacity);
    CHECK(length < capacity);
    CHECK(out[length] == '\0');
    CHECK(storage[capacity] == '#');
    if (capacity > 64 && capacity <= fullLength) {
      CHECK(contains(std::string(out), "[relatório cortado]"));
    }
    // No dangling UTF-8 lead byte at the end.
    if (length > 0) {
      const unsigned char last = static_cast<unsigned char>(out[length - 1]);
      CHECK(last < 0x80 || (last & 0xC0) == 0x80);
    }
  }
  char zero[1] = {'#'};
  CHECK(diag::format(s, zero, 0) == 0);
  CHECK(zero[0] == '#');
}

static void testBytes() {
  char text[24];
  diag::formatBytes(512, text, sizeof(text));
  CHECK(std::strcmp(text, "512 B") == 0);
  diag::formatBytes(12800, text, sizeof(text));
  CHECK(std::strcmp(text, "12,5 KB") == 0);
  diag::formatBytes(8ULL * 1024 * 1024, text, sizeof(text));
  CHECK(std::strcmp(text, "8,0 MB") == 0);
  diag::formatBytes(31914983424ULL, text, sizeof(text));
  CHECK(std::strcmp(text, "29,7 GB") == 0);
}

// ------------------------------------------------------------ boot stages

static void testBootStages() {
  health::StageRecord record;
  std::memset(&record, 0x5A, sizeof(record));
  CHECK(!health::stageValid(record));
  CHECK(health::interruptedStage(record, ResetKind::kPanic) == nullptr);

  health::markStage(record, "tela");
  CHECK(health::stageValid(record));
  const char* stage = health::interruptedStage(record, ResetKind::kPanic);
  CHECK(stage != nullptr && std::strcmp(stage, "tela") == 0);
  CHECK(health::interruptedStage(record, ResetKind::kWatchdog) != nullptr);
  CHECK(health::interruptedStage(record, ResetKind::kExternal) != nullptr);
  // A power-on reset is not the previous boot stopping by itself.
  CHECK(health::interruptedStage(record, ResetKind::kPowerOn) == nullptr);

  health::clearStage(record);
  CHECK(health::stageValid(record));
  CHECK(health::interruptedStage(record, ResetKind::kPanic) == nullptr);

  // A changed byte invalidates the record.
  health::markStage(record, "Wi-Fi");
  record.stage[0] = 'X';
  CHECK(!health::stageValid(record));

  // Long names are cut on a character boundary and stay terminated.
  const char* longName = "configurações e memória não volátil";
  health::markStage(record, longName);
  CHECK(health::stageValid(record));
  stage = health::interruptedStage(record, ResetKind::kPanic);
  CHECK(stage != nullptr && std::strlen(stage) <= health::kStageMax - 1);
  CHECK(std::strncmp(stage, longName, std::strlen(stage)) == 0);
  CHECK((static_cast<unsigned char>(longName[std::strlen(stage)]) & 0xC0) != 0x80);

  health::markStage(record, nullptr);
  CHECK(health::interruptedStage(record, ResetKind::kPanic) == nullptr);
}

int main() {
  testGarbageRecord();
  testPowerOnIgnoresRecord();
  testSafeModeAfterThreeCrashes();
  testStableSessionClearsStreak();
  testHeartbeatKeepsMinimumAndTruncates();
  testResetLabels();
  testMemoryLevels();
  testLogRotation();
  testDuration();
  testScreenStages();
  testCpuClock();
  testOptions();
  testReportContents();
  testReportVariants();
  testReportTruncation();
  testBytes();
  testBootStages();
  if (failures != 0) {
    std::fprintf(stderr, "health: %d falha(s)\n", failures);
    return 1;
  }
  std::printf("health: ok\n");
  return 0;
}
