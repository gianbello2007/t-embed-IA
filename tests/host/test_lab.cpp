// Host tests: Hardware Lab logic (IR frames, PN532 frames, radio register
// math, charger/gauge decoding, test tones, level meter, MicroSD pattern).
#include <cassert>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <vector>

#include "lab/AudioTools.h"
#include "lab/IrCodec.h"
#include "lab/Pn532Protocol.h"
#include "lab/PowerStatus.h"
#include "lab/RadioMath.h"
#include "lab/SdPattern.h"

static int failures = 0;
#define CHECK(cond)                                                    \
  do {                                                                 \
    if (!(cond)) {                                                     \
      std::fprintf(stderr, "%s:%d: falhou: %s\n", __FILE__, __LINE__, #cond); \
      ++failures;                                                      \
    }                                                                  \
  } while (0)

// ------------------------------------------------------------------ IR

// Receivers lengthen marks and shorten spaces; this mimics that.
static std::vector<uint16_t> distort(const uint16_t* p, size_t n, int markDelta, int spaceDelta) {
  std::vector<uint16_t> out(p, p + n);
  for (size_t i = 0; i < n; ++i) out[i] = static_cast<uint16_t>(out[i] + (i % 2 == 0 ? markDelta : spaceDelta));
  return out;
}

static void testIr() {
  uint16_t pulses[ir::kMaxPulses];
  ir::Frame f;
  f.protocol = ir::Protocol::kNec;
  f.address = 0x04;
  f.command = 0x08;
  size_t n = ir::encode(f, pulses, ir::kMaxPulses);
  CHECK(n == 67);
  CHECK(pulses[0] == 9000 && pulses[1] == 4500 && pulses[66] == 560);
  ir::Frame d;
  CHECK(ir::decode(pulses, n, d));
  CHECK(d.protocol == ir::Protocol::kNec && d.address == 0x04 && d.command == 0x08 && d.bits == 32);
  CHECK(d.raw == (0x04u | (0xFBu << 8) | (0x08u << 16) | (0xF7u << 24)));

  // Typical receiver distortion: +120 us marks, -120 us spaces.
  std::vector<uint16_t> real = distort(pulses, n, 120, -120);
  CHECK(ir::decode(real.data(), real.size(), d) && d.command == 0x08);

  // Broken inverse byte: rejected.
  std::vector<uint16_t> bad(pulses, pulses + n);
  bad[2 + 16 * 2 + 1] = bad[2 + 16 * 2 + 1] == 560 ? 1690 : 560;  // flip command bit 0
  CHECK(!ir::decode(bad.data(), bad.size(), d));

  // Extended address (no inverse).
  f.protocol = ir::Protocol::kNecExtended;
  f.address = 0x1234;
  f.command = 0x55;
  n = ir::encode(f, pulses, ir::kMaxPulses);
  CHECK(ir::decode(pulses, n, d) && d.protocol == ir::Protocol::kNecExtended && d.address == 0x1234 &&
        d.command == 0x55);

  // Repeat code.
  const uint16_t repeat[] = {9000, 2250, 560};
  CHECK(ir::decode(repeat, 3, d) && d.repeat && d.protocol == ir::Protocol::kNec);
  CHECK(ir::encode(d, pulses, ir::kMaxPulses) == 0);

  // Samsung32.
  f = ir::Frame();
  f.protocol = ir::Protocol::kSamsung;
  f.address = 0x07;
  f.command = 0x02;
  n = ir::encode(f, pulses, ir::kMaxPulses);
  CHECK(n == 67 && pulses[0] == 4500);
  CHECK(ir::decode(pulses, n, d) && d.protocol == ir::Protocol::kSamsung && d.address == 0x07 && d.command == 0x02);

  // Sony 12, 15 and 20 bits.
  for (uint8_t bits : {12, 15, 20}) {
    f = ir::Frame();
    f.protocol = ir::Protocol::kSony;
    f.bits = bits;
    f.command = 0x15;
    f.address = bits == 12 ? 0x01 : bits == 15 ? 0x97 : 0x1A3;
    n = ir::encode(f, pulses, ir::kMaxPulses);
    CHECK(n == 1u + 2u * bits);
    std::vector<uint16_t> s = distort(pulses, n, 100, -100);
    CHECK(ir::decode(s.data(), s.size(), d));
    CHECK(d.protocol == ir::Protocol::kSony && d.bits == bits && d.command == 0x15 && d.address == f.address);
  }
  CHECK(ir::transmissions(ir::Protocol::kSony) == 3 && ir::carrierHz(ir::Protocol::kSony) == 40000);

  // Noise and truncated frames.
  const uint16_t noise[] = {300, 800, 1200, 400, 9000};
  CHECK(!ir::decode(noise, 5, d) && d.protocol == ir::Protocol::kUnknown);
  f = ir::Frame();
  f.protocol = ir::Protocol::kNec;
  n = ir::encode(f, pulses, ir::kMaxPulses);
  CHECK(!ir::decode(pulses, n - 10, d));
  CHECK(ir::encode(f, pulses, 10) == 0);  // does not fit

  CHECK(ir::matches(560, 560) && ir::matches(700, 560) && !ir::matches(1690, 560) && !ir::matches(560, 1690));
}

// ------------------------------------------------------------------ PN532

static void testPn532() {
  uint8_t frame[pn532::kMaxFrame];
  size_t n = pn532::buildCommand(pn532::kCmdGetFirmwareVersion, nullptr, 0, frame, sizeof(frame));
  const uint8_t expected[] = {0x00, 0x00, 0xFF, 0x02, 0xFE, 0xD4, 0x02, 0x2A, 0x00};
  CHECK(n == sizeof(expected) && memcmp(frame, expected, n) == 0);

  const uint8_t sam[] = {0x01, 0x14, 0x01};
  n = pn532::buildCommand(pn532::kCmdSamConfiguration, sam, 3, frame, sizeof(frame));
  const uint8_t samFrame[] = {0x00, 0x00, 0xFF, 0x05, 0xFB, 0xD4, 0x14, 0x01, 0x14, 0x01, 0x02, 0x00};
  CHECK(n == sizeof(samFrame) && memcmp(frame, samFrame, n) == 0);
  CHECK(pn532::buildCommand(0x02, sam, 3, frame, 8) == 0);

  const uint8_t ack[] = {0x00, 0x00, 0xFF, 0x00, 0xFF, 0x00};
  CHECK(pn532::isAck(ack, sizeof(ack)));
  const uint8_t nack[] = {0x00, 0x00, 0xFF, 0xFF, 0x00, 0x00};
  CHECK(!pn532::isAck(nack, sizeof(nack)));

  // Firmware answer: IC 0x32, v1.6, support 0x07.
  const uint8_t fw[] = {0x00, 0x00, 0xFF, 0x06, 0xFA, 0xD5, 0x03, 0x32, 0x01, 0x06, 0x07, 0xE8, 0x00};
  const uint8_t* payload = nullptr;
  size_t length = 0;
  CHECK(pn532::parseResponse(fw, sizeof(fw), pn532::kCmdGetFirmwareVersion, payload, length));
  pn532::Firmware info;
  CHECK(pn532::parseFirmware(payload, length, info) && info.ic == 0x32 && info.version == 1 &&
        info.revision == 6 && info.support == 7);
  // Bad checksum and wrong command are rejected; so is an ACK.
  uint8_t broken[sizeof(fw)];
  memcpy(broken, fw, sizeof(fw));
  broken[11] ^= 1;
  CHECK(!pn532::parseResponse(broken, sizeof(broken), pn532::kCmdGetFirmwareVersion, payload, length));
  CHECK(!pn532::parseResponse(fw, sizeof(fw), pn532::kCmdSamConfiguration, payload, length));
  CHECK(!pn532::parseResponse(ack, sizeof(ack), pn532::kCmdGetFirmwareVersion, payload, length));

  // InListPassiveTarget: MIFARE Classic 1K, UID 04:A2:1B:7C.
  const uint8_t data[] = {0xD5, 0x4B, 0x01, 0x01, 0x00, 0x04, 0x08, 0x04, 0x04, 0xA2, 0x1B, 0x7C};
  n = 0;
  uint8_t resp[32] = {0x00, 0x00, 0xFF, sizeof(data), static_cast<uint8_t>(0x100 - sizeof(data))};
  n = 5;
  uint8_t sum = 0;
  for (uint8_t b : data) {
    resp[n++] = b;
    sum = static_cast<uint8_t>(sum + b);
  }
  resp[n++] = static_cast<uint8_t>(0x100 - sum);
  resp[n++] = 0x00;
  CHECK(pn532::parseResponse(resp, n, pn532::kCmdInListPassiveTarget, payload, length));
  pn532::TypeACard card;
  CHECK(pn532::parseTypeA(payload, length, card) == 1);
  CHECK(card.atqa == 0x0004 && card.sak == 0x08 && card.uidLength == 4);
  CHECK(strcmp(pn532::cardType(card), "MIFARE Classic 1K") == 0);
  char uid[32];
  pn532::formatUid(card, uid, sizeof(uid));
  CHECK(strcmp(uid, "04:A2:1B:7C") == 0);

  // No card.
  const uint8_t none[] = {0x00};
  CHECK(pn532::parseTypeA(none, 1, card) == 0);
  // NTAG (7-byte UID) and DESFire.
  const uint8_t ntag[] = {0x01, 0x01, 0x00, 0x44, 0x00, 0x07, 0x04, 0x11, 0x22, 0x33, 0x44, 0x55, 0x66};
  CHECK(pn532::parseTypeA(ntag, sizeof(ntag), card) == 1 && card.uidLength == 7);
  CHECK(strcmp(pn532::cardType(card), "MIFARE Ultralight / NTAG") == 0);
  card.sak = 0x20;
  card.atqa = 0x0344;
  CHECK(strcmp(pn532::cardType(card), "MIFARE DESFire") == 0);
  // Truncated UID.
  const uint8_t shortUid[] = {0x01, 0x01, 0x00, 0x04, 0x08, 0x04, 0x01};
  CHECK(pn532::parseTypeA(shortUid, sizeof(shortUid), card) == -1);
}

// ------------------------------------------------------------------ radios

static void testRadio() {
  CHECK(radio::cc1101FrequencyWord(433920000) == 0x10B071);
  CHECK(radio::cc1101FrequencyWord(315000000) == 0x0C1D8A || radio::cc1101FrequencyWord(315000000) == 0x0C1D8B);
  const uint32_t back = radio::cc1101FrequencyHz(radio::cc1101FrequencyWord(868350000));
  CHECK(back > 868350000 - 400 && back < 868350000 + 400);  // one step is 397 Hz
  CHECK(std::fabs(radio::cc1101RssiDbm(0) + 74.0f) < 0.01f);
  CHECK(std::fabs(radio::cc1101RssiDbm(0x80) + 138.0f) < 0.01f);
  CHECK(std::fabs(radio::cc1101RssiDbm(0x7F) + 10.5f) < 0.01f);
  CHECK(std::fabs(radio::cc1101RssiDbm(0xEC) + 84.0f) < 0.01f);  // -20/2 - 74
  CHECK(strcmp(radio::cc1101StateName(0x01), "ocioso") == 0);
  CHECK(strcmp(radio::cc1101StateName(0x0D), "recebendo") == 0);
  CHECK(radio::cc1101Plausible(0x00, 0x14) && !radio::cc1101Plausible(0xFF, 0xFF) && !radio::cc1101Plausible(0, 0));
  CHECK(radio::cc1101Band(0).sw1 && !radio::cc1101Band(0).sw0);
  CHECK(radio::cc1101Band(1).sw1 && radio::cc1101Band(1).sw0 && radio::cc1101Band(1).hz == 433920000);
  CHECK(!radio::cc1101Band(2).sw1 && radio::cc1101Band(2).sw0);
  CHECK(radio::cc1101Band(99).hz == 433920000);

  radio::Nrf24Probe p;
  p.status = p.config = p.setupAw = p.rfChannel = p.rfSetup = p.fifoStatus = 0xFF;
  CHECK(radio::nrf24Classify(p) == radio::Nrf24Verdict::kAbsentHigh);
  p = radio::Nrf24Probe();
  CHECK(radio::nrf24Classify(p) == radio::Nrf24Verdict::kAbsentLow);
  p.status = 0x0E;
  p.config = 0x08;
  p.setupAw = 0x03;
  p.rfChannel = 0x02;
  p.rfSetup = 0x0F;
  p.fifoStatus = 0x11;
  p.roundTrip = true;
  p.powerUp = true;
  CHECK(radio::nrf24Classify(p) == radio::Nrf24Verdict::kPresent);
  p.roundTrip = false;
  CHECK(radio::nrf24Classify(p) == radio::Nrf24Verdict::kInconsistent);
}

// ------------------------------------------------------------------ power

static void testPower() {
  power::ChargerStatus s = power::decodeReg0B(0x00);
  CHECK(strcmp(s.input, "sem entrada") == 0 && strcmp(s.charge, "sem carga") == 0 && !s.powerGood);
  s = power::decodeReg0B(0x34);  // 001 10 1 0 0: USB SDP, fast charge, power good
  CHECK(strcmp(s.input, "USB (SDP, 500 mA)") == 0 && strcmp(s.charge, "carga rápida") == 0 && s.powerGood);
  s = power::decodeReg0B(0xFD);
  CHECK(strcmp(s.input, "OTG (placa fornecendo)") == 0 && strcmp(s.charge, "carga completa") == 0 &&
        s.powerGood && s.vsysRegulation);
  char text[96];
  power::describeFaults(0x00, text, sizeof(text));
  CHECK(strcmp(text, "nenhuma") == 0);
  power::describeFaults(0xA8 | 0x05, text, sizeof(text));  // watchdog, charge 10, BATOVP, NTC cold
  CHECK(strstr(text, "watchdog") && strstr(text, "temperatura do chip") && strstr(text, "sobretensão") &&
        strstr(text, "NTC gelado"));
  power::describeFaults(0xFF, text, 12);  // truncated, still terminated
  CHECK(strlen(text) < 12);
  CHECK(power::isBq25896(0x02) && power::chargerRevision(0x02) == 2 && !power::isBq25896(0x08));
  power::describeGaugeFlags(0x0209, text, sizeof(text));  // DSG, BATTPRES, FC
  CHECK(strstr(text, "descarregando") && strstr(text, "carga completa") && !strstr(text, "NÃO"));
  power::describeGaugeFlags(0x0000, text, sizeof(text));
  CHECK(strstr(text, "NÃO detectada"));
  power::formatMinutes(0xFFFF, text, sizeof(text));
  CHECK(strcmp(text, "—") == 0);
  power::formatMinutes(205, text, sizeof(text));
  CHECK(strcmp(text, "3 h 25 min") == 0);
  power::formatMinutes(45, text, sizeof(text));
  CHECK(strcmp(text, "45 min") == 0);
}

// ------------------------------------------------------------------ audio

static void testAudio() {
  audio::ToneSynth synth;
  synth.start(audio::Program::kTone, 16000, 1000, 1000, 95);
  std::vector<int16_t> pcm;
  int16_t block[300];
  size_t got;
  while ((got = synth.render(block, 300)) > 0) pcm.insert(pcm.end(), block, block + got);
  CHECK(pcm.size() == 16000 && synth.finished());
  // ~2000 zero crossings for 1 kHz over 1 s.
  int crossings = 0;
  for (size_t i = 1; i < pcm.size(); ++i) crossings += (pcm[i - 1] < 0) != (pcm[i] < 0);
  CHECK(crossings > 1980 && crossings < 2020);
  // Fades: silent edges, loud middle.
  CHECK(std::abs(pcm[0]) < 50 && std::abs(pcm.back()) < 400);
  audio::LevelMeter meter(16000);
  meter.add(pcm.data(), pcm.size());
  // 95% volume = 0.9025 of full scale: peak ~29570, RMS -3.9 dBFS, no clipping.
  CHECK(meter.peak() > 29400 && meter.peak() < 29700 && meter.clipped() == 0);
  CHECK(std::fabs(meter.rmsDbfs() + 3.9f) < 0.3f);
  CHECK(std::fabs(meter.dc()) < 5.0f);
  CHECK(std::fabs(meter.noiseFloorDbfs() - meter.rmsDbfs()) < 1.0f);  // steady tone
  // A full-scale tone counts as clipping.
  synth.start(audio::Program::kTone, 16000, 1000, 100, 100);
  meter.reset();
  while ((got = synth.render(block, 300)) > 0) meter.add(block, got);
  CHECK(meter.clipped() > 0);

  // Volume is perceptual: 50% is a quarter of the amplitude (-12 dB).
  synth.start(audio::Program::kTone, 16000, 440, 500, 50);
  meter.reset();
  while ((got = synth.render(block, 300)) > 0) meter.add(block, got);
  CHECK(std::fabs(meter.rmsDbfs() + 15.0f) < 0.5f);
  synth.start(audio::Program::kTone, 16000, 440, 100, 0);
  meter.reset();
  while ((got = synth.render(block, 300)) > 0) meter.add(block, got);
  CHECK(meter.peak() == 0 && meter.rmsDbfs() <= -96.0f);

  // Sweep rises; the scale steps through 8 notes.
  synth.start(audio::Program::kSweep, 16000, 0, 2000, 80);
  synth.render(block, 300);
  const uint32_t low = synth.currentFrequency();
  while (synth.progress() < 0.9f) synth.render(block, 300);
  CHECK(low < 150 && synth.currentFrequency() > 4000);
  synth.start(audio::Program::kScale, 16000, 0, 1600, 80);
  synth.render(block, 300);
  CHECK(synth.currentFrequency() == 523);
  while (synth.progress() < 0.99f) synth.render(block, 300);
  CHECK(synth.currentFrequency() == 1047);

  // Noise floor: quiet half then loud half.
  std::vector<int16_t> mixed(16000, 0);
  for (size_t i = 0; i < 8000; ++i) mixed[i] = static_cast<int16_t>((i % 2) ? 30 : -30);
  for (size_t i = 8000; i < 16000; ++i) mixed[i] = static_cast<int16_t>((i % 2) ? 20000 : -20000);
  meter.reset();
  meter.add(mixed.data(), mixed.size());
  CHECK(meter.noiseFloorDbfs() < -60.0f && meter.rmsDbfs() > -10.0f);
  CHECK(audio::LevelMeter::toDbfs(0) == -96.0f);
}

// ------------------------------------------------------------------ MicroSD

static void testSdPattern() {
  std::vector<uint8_t> a(8192), b(8192);
  sdtest::fill(a.data(), a.size(), 0, 1234);
  sdtest::fill(b.data(), b.size(), 8192, 1234);
  CHECK(a != b);  // offset matters
  CHECK(sdtest::verify(a.data(), a.size(), 0, 1234) == -1);
  CHECK(sdtest::verify(b.data(), b.size(), 0, 1234) != -1);  // misplaced block
  CHECK(sdtest::verify(a.data(), a.size(), 0, 99) != -1);    // stale run
  a[5000] ^= 0x10;
  CHECK(sdtest::verify(a.data(), a.size(), 0, 1234) == 5000);
  // Filling in pieces equals filling at once.
  std::vector<uint8_t> whole(1000), parts(1000);
  sdtest::fill(whole.data(), 1000, 77, 5);
  sdtest::fill(parts.data(), 333, 77, 5);
  sdtest::fill(parts.data() + 333, 667, 77 + 333, 5);
  CHECK(whole == parts);
  CHECK(sdtest::kilobytesPerSecond(1024 * 1024, 1000000) == 1024);
  CHECK(sdtest::kilobytesPerSecond(100, 0) == 0);
}

int main() {
  testIr();
  testPn532();
  testRadio();
  testPower();
  testAudio();
  testSdPattern();
  if (failures != 0) {
    std::fprintf(stderr, "lab: %d falha(s)\n", failures);
    return 1;
  }
  std::puts("lab: ok");
  return 0;
}
