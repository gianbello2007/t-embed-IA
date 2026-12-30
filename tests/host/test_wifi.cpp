// Host tests: Wi-Fi connection logic (services/WiFiLogic.h).
//
// The bugs these cover: WiFi.status() in the Arduino core 2.0.x keeps the
// previous attempt's failure, so the old code cut every retry short 2 s
// after WiFi.begin(); the core reports an asynchronous scan as failed after
// 6 s, which the old code took as "no network"; and rc.4/rc.5 made a single
// association per attempt, so a router that turns the first one down (the
// Bruce firmware gets automatic retries from its core) never let the board
// in: "ele tenta e tenta mas nunca conecta".
#include <cstdio>
#include <cstring>

#include "services/WiFiLogic.h"

static int failures = 0;
#define CHECK(cond)                                                           \
  do {                                                                        \
    if (!(cond)) {                                                            \
      std::fprintf(stderr, "%s:%d: falhou: %s\n", __FILE__, __LINE__, #cond); \
      ++failures;                                                             \
    }                                                                         \
  } while (0)

static void testSlowRouterIsNotCutShort() {
  // No event: a router that takes long to answer still gets its chance.
  wifi::Attempt attempt;
  attempt.start(1000);
  CHECK(!attempt.failed(1000 + 2500));
  CHECK(!attempt.failed(1000 + 15000));
  CHECK(!attempt.retryDue(1000 + 15000));
  CHECK(attempt.failed(1000 + wifi::kAttemptTimeoutMs));
  CHECK(attempt.reason() == 0);
  CHECK(!attempt.everJoined());
  CHECK(attempt.tries() == 1);
}

static void testEventFromAnEarlierAttemptIsIgnored() {
  // The previous attempt's failure arrives (or is still pending) after the
  // new one started being set up: it is stamped before start and ignored.
  wifi::Attempt attempt;
  attempt.start(5000);
  attempt.drop(wifi::kNoApFound, 4990);
  attempt.joined(4995);
  CHECK(!attempt.retryDue(5000 + 3000));
  CHECK(!attempt.failed(5000 + 3000));
  CHECK(attempt.reason() == 0);
  CHECK(!attempt.everJoined());
}

static void testOurOwnDisconnectIsIgnored() {
  // WiFi.disconnect(), WiFi.reconnect() and WiFi.begin() with a new
  // configuration produce "ASSOC_LEAVE" a moment later: not a failure.
  wifi::Attempt attempt;
  attempt.start(5000);
  attempt.drop(wifi::kAssocLeave, 5020);
  CHECK(!attempt.retryDue(5000 + 4000));
  CHECK(!attempt.failed(5000 + 4000));
  CHECK(attempt.trailCount() == 0);
}

static void testRouterThatTurnsDownTheFirstTry() {
  // The case behind "nunca conecta": first association refused, the next
  // one accepted.  The attempt must try again instead of giving up.
  wifi::Attempt attempt;
  attempt.start(5000);
  attempt.drop(wifi::kAuthExpire, 6000);
  CHECK(!attempt.failed(6000 + 500));
  CHECK(!attempt.retryDue(6000 + 500));  // room for the core's own retry
  CHECK(attempt.retryDue(6000 + wifi::kRetryDelayMs));
  CHECK(attempt.tries() == 2);
  CHECK(!attempt.retryDue(6000 + wifi::kRetryDelayMs + 10));  // once per failure
  CHECK(!attempt.failed(6000 + wifi::kRetryDelayMs + 3000));
  CHECK(attempt.reason() == wifi::kAuthExpire);
}

static void testCoreRetryIsGivenRoom() {
  // After the first failure since boot the core reconnects by itself; when
  // that joins the router, no retry of ours interrupts it.
  wifi::Attempt attempt;
  attempt.start(5000);
  attempt.drop(wifi::kConnectionFail, 6000);
  attempt.joined(6400);
  CHECK(!attempt.retryDue(6000 + 2 * wifi::kRetryDelayMs));
  CHECK(!attempt.failed(6000 + 2 * wifi::kRetryDelayMs));
  CHECK(attempt.isJoined());
}

static void testWrongPasswordGivesUpAfterAllTries() {
  wifi::Attempt attempt;
  attempt.start(0);
  uint32_t t = 0;
  for (uint8_t i = 1; i < wifi::kMaxTries; ++i) {
    t += 2000;
    attempt.joined(t - 500);
    attempt.drop(wifi::kFourWayHandshakeTimeout, t);
    CHECK(!attempt.failed(t + 100));
    t += wifi::kRetryDelayMs;
    CHECK(attempt.retryDue(t));
    CHECK(attempt.tries() == i + 1);
  }
  t += 2000;
  attempt.drop(wifi::kFourWayHandshakeTimeout, t);
  CHECK(!attempt.retryDue(t + wifi::kRetryDelayMs));  // no fifth try
  CHECK(!attempt.failed(t + 100));
  CHECK(attempt.failed(t + wifi::kRetryDelayMs));
  CHECK(attempt.reason() == wifi::kFourWayHandshakeTimeout);
  CHECK(attempt.trailCount() == wifi::kMaxTries);
  CHECK(attempt.trail(0) == wifi::kFourWayHandshakeTimeout);
  CHECK(attempt.everJoined());
  // A new attempt starts clean.
  attempt.start(t + 5000);
  CHECK(attempt.tries() == 1);
  CHECK(attempt.trailCount() == 0);
  CHECK(attempt.reason() == 0);
  CHECK(!attempt.everJoined());
  CHECK(!attempt.failed(t + 5100));
}

static void testDhcpGetsItsOwnTime() {
  // Joined late in the attempt: DHCP still gets kDhcpTimeoutMs.
  wifi::Attempt attempt;
  attempt.start(0);
  attempt.joined(20000);
  CHECK(!attempt.failed(wifi::kAttemptTimeoutMs));
  CHECK(!attempt.failed(20000 + wifi::kDhcpTimeoutMs - 1));
  CHECK(attempt.failed(20000 + wifi::kDhcpTimeoutMs));
  CHECK(attempt.reason() == 0);
  CHECK(attempt.everJoined());  // "entrou na rede mas não recebeu IP"
  // Joined early and no address for the whole attempt: over at the deadline.
  attempt.start(100000);
  attempt.joined(102000);
  CHECK(attempt.failed(100000 + wifi::kAttemptTimeoutMs));
}

static void testDeadlineStopsRetries() {
  wifi::Attempt attempt;
  attempt.start(0);
  attempt.drop(wifi::kAuthExpire, wifi::kAttemptTimeoutMs - 1000);
  CHECK(!attempt.retryDue(wifi::kAttemptTimeoutMs + 600));
  CHECK(attempt.failed(wifi::kAttemptTimeoutMs + 600));
}

static void testTrailIsBounded() {
  wifi::Attempt attempt;
  attempt.start(0);
  for (uint32_t i = 1; i <= 10; ++i) attempt.drop(static_cast<uint8_t>(200 + i % 5), i * 100);
  CHECK(attempt.trailCount() == wifi::Attempt::kTrailMax);
  CHECK(attempt.trail(wifi::Attempt::kTrailMax) == 0);
}

static void testClockWrap() {
  wifi::Attempt attempt;
  attempt.start(0xFFFFF000u);
  attempt.drop(wifi::kNoApFound, 0xFFFFF000u - 50);  // before start
  CHECK(!attempt.failed(0x00000100u));                // 4.3 s later, across the wrap
  attempt.drop(wifi::kHandshakeTimeout, 0x00000200u);
  CHECK(!attempt.retryDue(0x00000300u));
  CHECK(attempt.retryDue(0x00000200u + wifi::kRetryDelayMs));
  CHECK(attempt.failed(0xFFFFF000u + wifi::kAttemptTimeoutMs));
  CHECK(attempt.reason() == wifi::kHandshakeTimeout);
}

static void testDriverRefusalIsRetried() {
  // esp_wifi_connect() refused (rc.7 checks it; rc.6 ignored the answer and
  // waited 25 s for an event that never came): try again after the quiet
  // time, without inventing a driver reason.
  wifi::Attempt attempt;
  attempt.start(5000);
  attempt.refused(5000);
  CHECK(!attempt.retryDue(5000 + 500));
  CHECK(attempt.retryDue(5000 + wifi::kRetryDelayMs));
  CHECK(attempt.tries() == 2);
  CHECK(attempt.reason() == 0);
  CHECK(attempt.trailCount() == 0);
  // Refused every time: gives up after the last try, not at the deadline.
  attempt.refused(7000);
  CHECK(attempt.retryDue(7000 + wifi::kRetryDelayMs));
  attempt.refused(9000);
  CHECK(attempt.retryDue(9000 + wifi::kRetryDelayMs));
  CHECK(attempt.tries() == wifi::kMaxTries);
  attempt.refused(11000);
  CHECK(!attempt.retryDue(11000 + wifi::kRetryDelayMs));
  CHECK(attempt.failed(11000 + wifi::kRetryDelayMs));
  // A refusal stamped before the attempt began belongs to the last one.
  wifi::Attempt next;
  next.start(20000);
  next.refused(19990);
  CHECK(!next.retryDue(20000 + 3000));
}

static void testScanWaitsPastTheCoreLimit() {
  // The board's report: "a busca falhou (-2)" 6 s after every scan.  The
  // core's async limit is 6 s; the scan may still deliver later.
  using wifi::ScanStep;
  CHECK(wifi::scanStep(-1, false, 1000) == ScanStep::kWait);
  CHECK(wifi::scanStep(-2, false, 6100) == ScanStep::kWait);
  CHECK(wifi::scanStep(9, false, 8200) == ScanStep::kDone);
  CHECK(wifi::scanStep(0, false, 3000) == ScanStep::kDone);  // nothing around: done, not failed
  CHECK(wifi::scanStep(-2, false, wifi::kScanTimeoutMs) == ScanStep::kGiveUp);
  CHECK(wifi::scanStep(-1, false, wifi::kScanTimeoutMs + 1) == ScanStep::kGiveUp);
  // Refused to start: no point waiting.
  CHECK(wifi::scanStep(-2, true, 10) == ScanStep::kGiveUp);
}

static bool has(const wifi::Advice& advice, const char* word) {
  for (const char* line : advice.lines) {
    if (std::strstr(line, word) != nullptr) return true;
  }
  return false;
}

static size_t codePoints(const char* text) {
  size_t count = 0;
  for (; *text != '\0'; ++text) {
    if ((static_cast<unsigned char>(*text) & 0xC0) != 0x80) ++count;
  }
  return count;
}

static void testAdvice() {
  wifi::Findings f;
  f.scanFinished = true;
  f.savedSeen = false;
  CHECK(has(wifi::advise(f), "2,4 GHz"));  // 5 GHz-only network or hotspot

  f.savedSeen = true;
  f.rssi = -60;
  f.auth = wifi::kWep;
  CHECK(has(wifi::advise(f), "não suportada"));
  f.auth = wifi::kWpa2Enterprise;
  CHECK(has(wifi::advise(f), "não suportada"));

  f.auth = wifi::kWpa2Wpa3Psk;
  CHECK(wifi::advise(f).lines[0][0] == '\0');  // nothing failed yet: no advice

  f.attempted = true;
  f.rssi = -86;
  CHECK(has(wifi::advise(f), "fraco"));
  f.rssi = -60;
  f.reason = wifi::kFourWayHandshakeTimeout;
  CHECK(has(wifi::advise(f), "senha"));
  f.reason = wifi::kAuthFail;
  CHECK(has(wifi::advise(f), "senha"));
  f.reason = wifi::kNoApFound;
  CHECK(has(wifi::advise(f), "WPA3"));
  f.reason = wifi::kAssocTooMany;
  CHECK(has(wifi::advise(f), "cheio"));
  f.reason = 0;
  f.joined = true;
  CHECK(has(wifi::advise(f), "sem IP"));
  f.joined = false;
  CHECK(has(wifi::advise(f), "Não conectou"));

  // A scan that gave up says nothing about where the network is.
  f.scanFinished = false;
  f.savedSeen = false;
  f.reason = wifi::kConnectionFail;
  CHECK(has(wifi::advise(f), "Não conectou"));

  // Every line fits the settings list (about 34 characters).
  const uint8_t reasons[] = {0, wifi::kAuthFail, wifi::kNoApFound, wifi::kAssocTooMany, wifi::kConnectionFail};
  for (int seen = 0; seen < 2; ++seen) {
    for (uint8_t reason : reasons) {
      for (int joined = 0; joined < 2; ++joined) {
        wifi::Findings g;
        g.scanFinished = true;
        g.savedSeen = seen != 0;
        g.rssi = -90;
        g.attempted = true;
        g.reason = reason;
        g.joined = joined != 0;
        const wifi::Advice advice = wifi::advise(g);
        for (const char* line : advice.lines) CHECK(codePoints(line) <= 34);
      }
    }
  }
}

static void testLabels() {
  CHECK(std::strcmp(wifi::reasonLabel(wifi::kAuthFail), "senha incorreta") == 0);
  CHECK(std::strcmp(wifi::reasonLabel(wifi::kBeaconTimeout), "sinal do roteador perdido") == 0);
  CHECK(std::strcmp(wifi::reasonLabel(wifi::kNoApFound), "rede não encontrada") == 0);
  CHECK(std::strcmp(wifi::reasonLabel(wifi::kFourWayHandshakeTimeout), "senha recusada ou sinal fraco") == 0);
  CHECK(std::strcmp(wifi::reasonLabel(77), "outro motivo") == 0);
  CHECK(wifi::voluntary(wifi::kAssocLeave));
  CHECK(!wifi::voluntary(wifi::kAuthFail));
  CHECK(std::strcmp(wifi::authLabel(wifi::kWpa2Wpa3Psk), "WPA2/WPA3") == 0);
  CHECK(std::strcmp(wifi::authLabel(wifi::kWpaPsk), "WPA") == 0);
  CHECK(std::strcmp(wifi::authLabel(42), "outra") == 0);
  CHECK(wifi::authSupported(wifi::kWpaPsk));
  CHECK(wifi::authSupported(wifi::kWpa3Psk));
  CHECK(wifi::authSupported(wifi::kOpen));
  CHECK(!wifi::authSupported(wifi::kWep));
  CHECK(!wifi::authSupported(wifi::kWapiPsk));
}

int main() {
  testSlowRouterIsNotCutShort();
  testEventFromAnEarlierAttemptIsIgnored();
  testOurOwnDisconnectIsIgnored();
  testRouterThatTurnsDownTheFirstTry();
  testCoreRetryIsGivenRoom();
  testWrongPasswordGivesUpAfterAllTries();
  testDhcpGetsItsOwnTime();
  testDeadlineStopsRetries();
  testTrailIsBounded();
  testClockWrap();
  testDriverRefusalIsRetried();
  testScanWaitsPastTheCoreLimit();
  testAdvice();
  testLabels();
  if (failures != 0) {
    std::fprintf(stderr, "wifi: %d falha(s)\n", failures);
    return 1;
  }
  std::printf("wifi: ok\n");
  return 0;
}
