// Host tests: Wi-Fi connection attempt logic (services/WiFiLogic.h).
//
// The bug these cover: WiFi.status() in the Arduino core 2.0.x keeps the
// previous attempt's failure, so the old code cut every retry short 2 s
// after WiFi.begin(), before the router could answer, and the board kept
// "trying many times" without connecting.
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
  // No event: a router that takes 6 s to answer still gets its chance.
  wifi::Attempt attempt;
  attempt.start(1000);
  CHECK(!attempt.failed(1000 + 2500));
  CHECK(!attempt.failed(1000 + 6000));
  CHECK(attempt.failed(1000 + wifi::kConnectTimeoutMs));
  CHECK(attempt.reason() == 0);
}

static void testEventFromAnEarlierAttemptIsIgnored() {
  // The previous attempt's failure arrives (or is still pending) after the
  // new one started being set up: it is stamped before start and ignored.
  wifi::Attempt attempt;
  attempt.start(5000);
  attempt.drop(wifi::kNoApFound, 4990);
  CHECK(!attempt.failed(5000 + 3000));
  CHECK(attempt.reason() == 0);
}

static void testOurOwnDisconnectIsIgnored() {
  // WiFi.disconnect() / WiFi.begin() with a new configuration produce
  // "ASSOC_LEAVE" a moment later: not a failure of the new attempt.
  wifi::Attempt attempt;
  attempt.start(5000);
  attempt.drop(wifi::kAssocLeave, 5020);
  CHECK(!attempt.failed(5000 + 4000));
}

static void testRealFailureEndsAfterGrace() {
  wifi::Attempt attempt;
  attempt.start(5000);
  attempt.drop(wifi::kAuthFail, 6200);
  CHECK(!attempt.failed(6200 + 500));  // the core may still retry once
  CHECK(attempt.failed(6200 + wifi::kDropGraceMs));
  CHECK(attempt.reason() == wifi::kAuthFail);
  // The first reason is kept: it is the one that explains the failure.
  attempt.drop(wifi::kBeaconTimeout, 6300);
  CHECK(attempt.reason() == wifi::kAuthFail);
  // A new attempt starts clean.
  attempt.start(9000);
  CHECK(!attempt.failed(9100));
  CHECK(attempt.reason() == 0);
}

static void testClockWrap() {
  wifi::Attempt attempt;
  attempt.start(0xFFFFF000u);
  attempt.drop(wifi::kNoApFound, 0xFFFFF000u - 50);  // before start, across nothing
  CHECK(!attempt.failed(0x00000100u));                // 4.3 s later, across the wrap
  attempt.drop(wifi::kHandshakeTimeout, 0x00000200u);
  CHECK(attempt.failed(0x00000200u + wifi::kDropGraceMs));
  CHECK(attempt.reason() == wifi::kHandshakeTimeout);
}

static void testLabels() {
  CHECK(std::strcmp(wifi::reasonLabel(wifi::kAuthFail), "senha incorreta") == 0);
  CHECK(std::strcmp(wifi::reasonLabel(wifi::kBeaconTimeout), "sinal do roteador perdido") == 0);
  CHECK(std::strcmp(wifi::reasonLabel(wifi::kNoApFound), "rede não encontrada") == 0);
  CHECK(std::strcmp(wifi::reasonLabel(wifi::kFourWayHandshakeTimeout), "senha recusada ou sinal fraco") == 0);
  CHECK(std::strcmp(wifi::reasonLabel(77), "outro motivo") == 0);
  CHECK(wifi::voluntary(wifi::kAssocLeave));
  CHECK(!wifi::voluntary(wifi::kAuthFail));
}

int main() {
  testSlowRouterIsNotCutShort();
  testEventFromAnEarlierAttemptIsIgnored();
  testOurOwnDisconnectIsIgnored();
  testRealFailureEndsAfterGrace();
  testClockWrap();
  testLabels();
  if (failures != 0) {
    std::fprintf(stderr, "wifi: %d falha(s)\n", failures);
    return 1;
  }
  std::printf("wifi: ok\n");
  return 0;
}
