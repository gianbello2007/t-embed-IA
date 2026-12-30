// Host tests: the root certificate bundle (data/cert/x509_crt_bundle.bin).
//
// The bug this covers: the board showed "falha na conexão segura com
// generativelanguage.googleapis.com: X509 - A..." with Wi-Fi working.  The
// check of Arduino-ESP32 2.0.17 (WiFiClientSecure, esp_crt_bundle.c) only
// looks up the ISSUER of the topmost certificate the server sends, by binary
// search on its DER name, and fails with "X509 - A fatal error occurred"
// when it is not in the bundle.  Google's default chains end with GTS Root
// R1 / R4 cross-signed by GlobalSign Root CA, which the Mozilla store (our
// source) dropped in 2025.  The lookup below follows the core's code step by
// step, so a bundle that would fail on the board fails here.
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <string>
#include <vector>

#include "net/TlsError.h"

static int failures = 0;
#define CHECK(cond)                                                           \
  do {                                                                        \
    if (!(cond)) {                                                            \
      std::fprintf(stderr, "%s:%d: falhou: %s\n", __FILE__, __LINE__, #cond); \
      ++failures;                                                             \
    }                                                                         \
  } while (0)

static std::vector<uint8_t> fromHex(const char* hex) {
  std::vector<uint8_t> out;
  for (size_t i = 0; hex[i] != '\0' && hex[i + 1] != '\0'; i += 2) {
    unsigned value = 0;
    std::sscanf(hex + i, "%2x", &value);
    out.push_back(static_cast<uint8_t>(value));
  }
  return out;
}

struct Bundle {
  std::vector<uint8_t> data;
  std::vector<const uint8_t*> crts;  // as esp_crt_bundle_init builds it
};

static bool load(Bundle& bundle, const char* path) {
  FILE* file = std::fopen(path, "rb");
  if (file == nullptr) return false;
  uint8_t buffer[4096];
  size_t got;
  while ((got = std::fread(buffer, 1, sizeof(buffer), file)) > 0) bundle.data.insert(bundle.data.end(), buffer, buffer + got);
  std::fclose(file);
  if (bundle.data.size() < 2) return false;
  const uint16_t count = static_cast<uint16_t>(bundle.data[0] << 8 | bundle.data[1]);
  size_t offset = 2;
  for (uint16_t i = 0; i < count; ++i) {
    if (offset + 4 > bundle.data.size()) return false;
    const uint8_t* entry = bundle.data.data() + offset;
    const size_t nameLen = static_cast<size_t>(entry[0] << 8 | entry[1]);
    const size_t keyLen = static_cast<size_t>(entry[2] << 8 | entry[3]);
    offset += 4 + nameLen + keyLen;
    if (offset > bundle.data.size()) return false;
    bundle.crts.push_back(entry);
  }
  return offset == bundle.data.size();
}

// The core's lookup (esp_crt_verify_callback, arduino-esp32 2.0.17): binary
// search comparing the child's issuer with each entry's name, over the
// entry's name length.  Returns the entry or nullptr.
static const uint8_t* findIssuer(const Bundle& bundle, const std::vector<uint8_t>& issuer) {
  int start = 0;
  int end = static_cast<int>(bundle.crts.size()) - 1;
  int middle = (end - start) / 2;
  while (start <= end) {
    const uint8_t* entry = bundle.crts[static_cast<size_t>(middle)];
    const size_t nameLen = static_cast<size_t>(entry[0] << 8 | entry[1]);
    // memcmp reads nameLen bytes of the issuer, as on the board; issuers
    // here are complete names, so pad to stay inside the buffer.
    std::vector<uint8_t> padded(issuer);
    if (padded.size() < nameLen) padded.resize(nameLen, 0);
    const int cmp = std::memcmp(padded.data(), entry + 4, nameLen);
    if (cmp == 0) return entry;
    if (cmp < 0) {
      end = middle - 1;
    } else {
      start = middle + 1;
    }
    middle = (start + end) / 2;
  }
  return nullptr;
}

static void testFormatAndOrder(const Bundle& bundle) {
  CHECK(bundle.crts.size() >= 100);
  for (size_t i = 1; i < bundle.crts.size(); ++i) {
    const uint8_t* a = bundle.crts[i - 1];
    const uint8_t* b = bundle.crts[i];
    const std::string nameA(reinterpret_cast<const char*>(a + 4), static_cast<size_t>(a[0] << 8 | a[1]));
    const std::string nameB(reinterpret_cast<const char*>(b + 4), static_cast<size_t>(b[0] << 8 | b[1]));
    CHECK(nameA < nameB);  // sorted and without repeats: the search depends on it
  }
}

static void testRootsTheApisChainTo(const Bundle& bundle) {
  struct Root {
    const char* label;
    const char* subjectHex;
  };
  // DER subject names (= the issuer field of the certificate they sign).
  const Root roots[] = {
      // Top of Google's default chains: GTS Root R1 and R4 cross-signed by
      // it (generativelanguage.googleapis.com; Google-issued certificates of
      // api.anthropic.com).
      {"GlobalSign Root CA",
       "3057310b300906035504061302424531193017060355040a1310476c6f62616c5369676e206e762d73613110300e060355040b130752"
       "6f6f74204341311b301906035504031312476c6f62616c5369676e20526f6f74204341"},
      // Shorter chains (Leaf <- WR/WE <- GTS Root R1 / R4).
      {"GTS Root R1",
       "3047310b300906035504061302555331223020060355040a1319476f6f676c65205472757374205365727669636573204c4c43311430"
       "120603550403130b47545320526f6f74205231"},
      {"GTS Root R4",
       "3047310b300906035504061302555331223020060355040a1319476f6f676c65205472757374205365727669636573204c4c43311430"
       "120603550403130b47545320526f6f74205234"},
      // Let's Encrypt (api.anthropic.com has also used it).
      {"ISRG Root X1",
       "304f310b300906035504061302555331293027060355040a1320496e7465726e65742053656375726974792052657365617263682047"
       "726f7570311530130603550403130c4953524720526f6f74205831"},
      {"ISRG Root X2",
       "304f310b300906035504061302555331293027060355040a1320496e7465726e65742053656375726974792052657365617263682047"
       "726f7570311530130603550403130c4953524720526f6f74205832"},
  };
  for (const Root& root : roots) {
    const std::vector<uint8_t> subject = fromHex(root.subjectHex);
    const uint8_t* entry = findIssuer(bundle, subject);
    if (entry == nullptr) std::fprintf(stderr, "raiz ausente ou fora de ordem: %s\n", root.label);
    CHECK(entry != nullptr);
    if (entry == nullptr) continue;
    const size_t nameLen = static_cast<size_t>(entry[0] << 8 | entry[1]);
    const size_t keyLen = static_cast<size_t>(entry[2] << 8 | entry[3]);
    CHECK(nameLen == subject.size());
    CHECK(keyLen > 64);  // a SubjectPublicKeyInfo follows the name
  }
  // A name that is not there is not "found" by a prefix.
  CHECK(findIssuer(bundle, fromHex("3010310e300c06035504031305586e6f6e65")) == nullptr);
}

static void testTlsReasons() {
  // The board's error: now a reason that fits the two lines of the screen.
  CHECK(std::strcmp(net::tlsReason(-0x3000), "certificado do servidor não reconhecido") == 0);
  CHECK(std::strstr(net::tlsReason(-0x2880), "memória") != nullptr);
  CHECK(std::strstr(net::tlsReason(-0x7F00), "memória") != nullptr);
  CHECK(std::strstr(net::tlsReason(-0x2700), "relógio") != nullptr);
  CHECK(std::strstr(net::tlsReason(-1), "tempo") != nullptr);
  CHECK(net::tlsReason(-0x1234) == nullptr);
  CHECK(net::tlsReason(0) == nullptr);
  const int codes[] = {-0x3000, -0x2700, -0x2880, -0x7F00, -0x0010, -0x3F80, -0x4D80, -1, -0x6800,
                       -0x7780, -0x7880, -0x7280, -0x0050, -0x004C, -0x004E, -0x0042, -0x0044, -0x0052};
  for (const int code : codes) {
    const char* reason = net::tlsReason(code);
    CHECK(reason != nullptr);
    if (reason != nullptr) CHECK(std::strlen(reason) <= 44);  // bytes; leaves room for the host
  }
}

int main() {
  testTlsReasons();
  Bundle bundle;
  if (!load(bundle, "data/cert/x509_crt_bundle.bin")) {
    std::fprintf(stderr, "ca_bundle: data/cert/x509_crt_bundle.bin ausente ou malformado\n");
    return 1;
  }
  testFormatAndOrder(bundle);
  testRootsTheApisChainTo(bundle);
  if (failures != 0) {
    std::fprintf(stderr, "ca_bundle: %d falha(s)\n", failures);
    return 1;
  }
  std::printf("ca_bundle: ok (%zu raízes)\n", bundle.crts.size());
  return 0;
}
