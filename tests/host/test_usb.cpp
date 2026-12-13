// Host tests: USB HID layouts and the CDC transfer protocol (device side).
#include <cassert>
#include <cstdio>
#include <deque>
#include <string>
#include <vector>

#include "usb/KeyLayout.h"
#include "usb/TransferProtocol.h"

using hid::Layout;
using hid::Stroke;

static bool eq(const Stroke& s, uint8_t modifiers, uint8_t key) { return s.modifiers == modifiers && s.key == key; }

static size_t one(Layout layout, uint32_t cp, Stroke out[2]) { return hid::strokesFor(layout, cp, out); }

static void testAbnt2() {
  Stroke s[2];
  assert(one(Layout::kAbnt2, 0xE7, s) == 1 && eq(s[0], 0, 0x33));            // ç
  assert(one(Layout::kAbnt2, 0xC7, s) == 1 && eq(s[0], hid::kShift, 0x33));  // Ç
  assert(one(Layout::kAbnt2, 0xE3, s) == 2 && eq(s[0], 0, 0x34) && eq(s[1], 0, 0x04));  // ã = ~ a
  assert(one(Layout::kAbnt2, 0xC9, s) == 2 && eq(s[0], 0, 0x2F) && eq(s[1], hid::kShift, 0x08));  // É
  assert(one(Layout::kAbnt2, 0xEA, s) == 2 && eq(s[0], hid::kShift, 0x34) && eq(s[1], 0, 0x08));  // ê
  assert(one(Layout::kAbnt2, 0xE0, s) == 2 && eq(s[0], hid::kShift, 0x2F) && eq(s[1], 0, 0x04));  // à
  assert(one(Layout::kAbnt2, 0xFC, s) == 2 && eq(s[0], hid::kShift, 0x23) && eq(s[1], 0, 0x18));  // ü
  assert(one(Layout::kAbnt2, '/', s) == 1 && eq(s[0], 0, 0x54));
  assert(one(Layout::kAbnt2, '?', s) == 1 && eq(s[0], hid::kShift, 0x87));
  assert(one(Layout::kAbnt2, '"', s) == 1 && eq(s[0], hid::kShift, 0x35));
  assert(one(Layout::kAbnt2, '\'', s) == 1 && eq(s[0], 0, 0x35));
  assert(one(Layout::kAbnt2, ';', s) == 1 && eq(s[0], 0, 0x38));
  assert(one(Layout::kAbnt2, ':', s) == 1 && eq(s[0], hid::kShift, 0x38));
  assert(one(Layout::kAbnt2, '[', s) == 1 && eq(s[0], 0, 0x30));
  assert(one(Layout::kAbnt2, '}', s) == 1 && eq(s[0], hid::kShift, 0x32));
  assert(one(Layout::kAbnt2, '\\', s) == 1 && eq(s[0], 0, 0x64));
  assert(one(Layout::kAbnt2, '|', s) == 1 && eq(s[0], hid::kShift, 0x64));
  // Spacing accents: dead key followed by space.
  assert(one(Layout::kAbnt2, '~', s) == 2 && eq(s[0], 0, 0x34) && eq(s[1], 0, hid::kKeySpace));
  assert(one(Layout::kAbnt2, '^', s) == 2 && eq(s[0], hid::kShift, 0x34) && eq(s[1], 0, hid::kKeySpace));
  assert(one(Layout::kAbnt2, '`', s) == 2 && eq(s[0], hid::kShift, 0x2F));
  assert(one(Layout::kAbnt2, 0xB4, s) == 2 && eq(s[0], 0, 0x2F));  // ´
  // AltGr extras.
  assert(one(Layout::kAbnt2, 0xA7, s) == 1 && eq(s[0], hid::kAltGr, 0x2E));  // §
  assert(one(Layout::kAbnt2, 0xBA, s) == 1 && eq(s[0], hid::kAltGr, 0x32));  // º
  // Digits, letters and symbols on the number row.
  assert(one(Layout::kAbnt2, '0', s) == 1 && eq(s[0], 0, 0x27));
  assert(one(Layout::kAbnt2, '&', s) == 1 && eq(s[0], hid::kShift, 0x24));
  assert(one(Layout::kAbnt2, 'Z', s) == 1 && eq(s[0], hid::kShift, 0x1D));
  assert(one(Layout::kAbnt2, 0x20AC, s) == 0);  // € is not on ABNT2's documented AltGr keys
}

static void testUs() {
  Stroke s[2];
  assert(one(Layout::kUs, '"', s) == 1 && eq(s[0], hid::kShift, 0x34));
  assert(one(Layout::kUs, '\'', s) == 1 && eq(s[0], 0, 0x34));
  assert(one(Layout::kUs, '~', s) == 1 && eq(s[0], hid::kShift, 0x35));
  assert(one(Layout::kUs, '/', s) == 1 && eq(s[0], 0, 0x38));
  assert(one(Layout::kUs, '?', s) == 1 && eq(s[0], hid::kShift, 0x38));
  assert(one(Layout::kUs, ')', s) == 1 && eq(s[0], hid::kShift, 0x27));
  assert(one(Layout::kUs, '^', s) == 1 && eq(s[0], hid::kShift, 0x23));
  assert(one(Layout::kUs, 0xE3, s) == 0);  // ã: no dead keys on plain US
  assert(one(Layout::kUs, 0xE7, s) == 0);  // ç
  assert(one(Layout::kUs, 0x2019, s) == 1 && eq(s[0], 0, 0x34));  // ’ → '
}

static void testUsIntl() {
  Stroke s[2];
  assert(one(Layout::kUsInternational, '\'', s) == 2 && eq(s[0], 0, 0x34) && eq(s[1], 0, hid::kKeySpace));
  assert(one(Layout::kUsInternational, '"', s) == 2 && eq(s[0], hid::kShift, 0x34));
  assert(one(Layout::kUsInternational, '~', s) == 2 && eq(s[0], hid::kShift, 0x35));
  assert(one(Layout::kUsInternational, '`', s) == 2 && eq(s[0], 0, 0x35));
  assert(one(Layout::kUsInternational, '^', s) == 2 && eq(s[0], hid::kShift, 0x23));
  assert(one(Layout::kUsInternational, 0xE3, s) == 2 && eq(s[0], hid::kShift, 0x35) && eq(s[1], 0, 0x04));  // ã
  assert(one(Layout::kUsInternational, 0xE9, s) == 2 && eq(s[0], 0, 0x34) && eq(s[1], 0, 0x08));  // é
  assert(one(Layout::kUsInternational, 0xE7, s) == 1 && eq(s[0], hid::kAltGr, 0x36));  // ç
  assert(one(Layout::kUsInternational, 0xC7, s) == 1 && eq(s[0], hid::kAltGr | hid::kShift, 0x36));
  assert(one(Layout::kUsInternational, 0x20AC, s) == 1 && eq(s[0], hid::kAltGr, 0x22));  // €
  assert(one(Layout::kUsInternational, '/', s) == 1 && eq(s[0], 0, 0x38));
}

static PVector<Stroke> run(Layout layout, const char* text, hid::Conversion* conv = nullptr,
                           hid::Options options = hid::Options()) {
  PVector<Stroke> out;
  hid::Conversion c = hid::convert(layout, text, strlen(text), out, options);
  if (conv != nullptr) *conv = c;
  return out;
}

static void testConvert() {
  hid::Conversion c;
  auto out = run(Layout::kUs, "a\tb\r\nc", &c);
  assert(out.size() == 5);
  assert(eq(out[0], 0, 0x04) && eq(out[1], 0, hid::kKeyTab) && eq(out[2], 0, 0x05));
  assert(eq(out[3], 0, hid::kKeyEnter) && eq(out[4], 0, 0x06));
  assert(c.characters == 5 && c.typed == 5 && c.unsupported == 0 && c.lines == 2);

  hid::Options spaces;
  spaces.tabsAsSpaces = true;
  out = run(Layout::kUs, "\tx", &c, spaces);
  assert(out.size() == 5 && eq(out[3], 0, hid::kKeySpace) && eq(out[4], 0, 0x1B));

  hid::Options strip;
  strip.stripIndent = true;
  out = run(Layout::kUs, "  x\n\t y z", &c, strip);
  assert(out.size() == 5);  // x Enter y space z
  assert(eq(out[0], 0, 0x1B) && eq(out[1], 0, hid::kKeyEnter) && eq(out[2], 0, 0x1C));
  assert(eq(out[3], 0, hid::kKeySpace));

  // Unsupported characters are skipped, counted and sampled once each.
  out = run(Layout::kUs, "a日本😀日b", &c);
  assert(out.size() == 2);
  assert(c.unsupported == 4 && c.typed == 2 && c.characters == 6);
  assert(std::string(c.sample.data(), c.sample.size()) == "日本😀");

  // Portuguese text on ABNT2 and US-International types entirely.
  const char* pt = "Atenção: você já viu o ônibus à noite?";
  out = run(Layout::kAbnt2, pt, &c);
  assert(c.unsupported == 0 && c.typed == c.characters);
  out = run(Layout::kUsInternational, pt, &c);
  assert(c.unsupported == 0 && c.typed == c.characters);
  out = run(Layout::kUs, pt, &c);
  assert(c.unsupported == 6);  // ç ã ê á ô à

  // Typographic punctuation becomes ASCII; … becomes three dots.
  out = run(Layout::kUs, "\xE2\x80\x9Coi\xE2\x80\x9D \xE2\x80\x94 \xE2\x80\xA6", &c);
  assert(c.unsupported == 0);
  assert(out.size() == 4 + 1 + 1 + 1 + 3);
  assert(eq(out[0], hid::kShift, 0x34) && eq(out[5], 0, 0x2D) && eq(out[9], 0, 0x37));

  // Invalid or truncated UTF-8 is counted, never typed.
  out = run(Layout::kUs, "x\xC3", &c);
  assert(out.size() == 1 && c.unsupported == 1);
  out = run(Layout::kUs, "\xFFy", &c);
  assert(out.size() == 1 && c.unsupported == 1);

  assert(strcmp(hid::shortName(Layout::kUsInternational), "US-Intl") == 0);
}

// ------------------------------------------------------------------ protocol

static void testFrames() {
  const uint8_t digits[] = "123456789";
  assert(xfer::crc32(digits, 9) == 0xCBF43926u);
  // Incremental CRC equals the CRC of the whole buffer.
  assert(xfer::crc32(digits + 4, 5, xfer::crc32(digits, 4)) == 0xCBF43926u);

  uint8_t frame[xfer::kMaxFrame];
  const uint8_t payload[] = {1, 2, 3, 0xA5, 0x5A};
  const size_t n = xfer::encode(xfer::Type::kAck, 0x01020304, payload, sizeof(payload), frame);
  assert(n == sizeof(payload) + xfer::kFrameOverhead);

  xfer::Decoder d;
  // Garbage (including a lone magic byte) before the frame is skipped.
  const uint8_t junk[] = {0x00, 0xA5, 0x11, 0xA5};
  for (uint8_t b : junk) assert(!d.feed(b));
  bool got = false;
  for (size_t i = 0; i < n; ++i) got = d.feed(frame[i]);
  assert(got && d.type() == xfer::Type::kAck && d.seq() == 0x01020304u && d.length() == sizeof(payload));
  assert(memcmp(d.payload(), payload, sizeof(payload)) == 0);

  // A corrupted frame is rejected and counted; the next one decodes.
  frame[10] ^= 0x40;
  got = false;
  for (size_t i = 0; i < n; ++i) got = d.feed(frame[i]) || got;
  assert(!got && d.badFrames() >= 1);
  frame[10] ^= 0x40;
  for (size_t i = 0; i < n; ++i) got = d.feed(frame[i]);
  assert(got);

  // An impossible length is dropped right after the header.
  const uint32_t before = d.badFrames();
  uint8_t big[xfer::kHeaderSize] = {0xA5, 0x5A, 0x20, 0, 0, 0, 0, 0xFF, 0xFF};
  for (uint8_t b : big) assert(!d.feed(b));
  assert(d.badFrames() == before + 1);

  // A frame hidden behind a damaged one in the same burst is still found,
  // and two frames buffered together are both delivered (feed + next).
  xfer::Decoder small(32);
  uint8_t burst[3 * 64];
  size_t used = xfer::encode(xfer::Type::kAck, 1, payload, sizeof(payload), burst);
  burst[3] ^= 0x01;  // damage the first frame's seq
  used += xfer::encode(xfer::Type::kNak, 2, payload, 4, burst + used);
  int frames = 0;
  uint32_t lastSeq = 0;
  for (size_t i = 0; i < used; ++i) {
    if (!small.feed(burst[i])) continue;
    do {
      ++frames;
      lastSeq = small.seq();
    } while (small.next());
  }
  assert(frames == 1 && lastSeq == 2);
  // A length above the decoder's limit is rejected without waiting for it.
  uint8_t control[xfer::kHeaderSize] = {0xA5, 0x5A, 0x11, 0, 0, 0, 0, 33, 0};
  const uint32_t bad = small.badFrames();
  for (uint8_t b : control) small.feed(b);
  assert(small.badFrames() == bad + 1);
}

// In-memory link with a fake clock and a minimal receiver written from the
// protocol description (the Python receiver is tested end to end separately).
struct Link : xfer::Sender::Io {
  std::deque<uint8_t> toDevice;
  std::vector<std::vector<uint8_t>> fromDevice;  // one entry per frame written
  std::vector<uint8_t> file;
  uint32_t clock{0};
  size_t write(const uint8_t* data, size_t length) override {
    fromDevice.emplace_back(data, data + length);
    return length;
  }
  size_t read(uint8_t* out, size_t length) override {
    size_t n = 0;
    while (n < length && !toDevice.empty()) {
      out[n++] = toDevice.front();
      toDevice.pop_front();
    }
    return n;
  }
  uint32_t now() override { return clock; }
  size_t readFile(uint32_t offset, uint8_t* out, size_t length) override {
    if (offset + length > file.size()) return 0;
    memcpy(out, file.data() + offset, length);
    return length;
  }
  void send(xfer::Type type, uint32_t seq, const std::vector<uint8_t>& payload) {
    uint8_t frame[xfer::kMaxFrame];
    const size_t n = xfer::encode(type, seq, payload.data(), payload.size(), frame);
    toDevice.insert(toDevice.end(), frame, frame + n);
  }
};

struct MiniReceiver {
  Link& link;
  xfer::Decoder decoder;
  std::vector<uint8_t> received;
  uint32_t id{0}, expected{0}, endCrc{0};
  bool done{false};
  int dropData{-1};      // block index whose first copy is "lost"
  int nakData{-1};       // block index answered once with NAK
  bool reject{false};
  bool cancelAt1{false};
  bool silent{false};
  size_t processed{0};

  explicit MiniReceiver(Link& l) : link(l) {}

  static std::vector<uint8_t> idPayload(uint32_t id) {
    std::vector<uint8_t> p(4);
    xfer::put32(p.data(), id);
    return p;
  }

  void pump() {
    while (processed < link.fromDevice.size()) {
      const auto frame = link.fromDevice[processed++];
      for (uint8_t b : frame) {
        if (!decoder.feed(b)) continue;
        handle(decoder.type(), decoder.seq(), decoder.payload(), decoder.length());
      }
    }
  }

  void handle(xfer::Type type, uint32_t seq, const uint8_t* p, size_t len) {
    if (silent) return;
    switch (type) {
      case xfer::Type::kOffer: {
        id = xfer::get32(p);
        if (reject) {
          auto r = idPayload(id);
          const char* why = "sem espaco";
          r.insert(r.end(), why, why + strlen(why));
          link.send(xfer::Type::kReject, 0, r);
          break;
        }
        auto a = idPayload(id);
        const char* name = "salvo.txt";
        a.insert(a.end(), name, name + strlen(name));
        link.send(xfer::Type::kAccept, 0, a);
        break;
      }
      case xfer::Type::kData:
        if (static_cast<int>(seq) == dropData) {
          dropData = -1;
          break;
        }
        if (static_cast<int>(seq) == nakData) {
          nakData = -1;
          link.send(xfer::Type::kNak, expected, idPayload(id));
          break;
        }
        if (cancelAt1 && seq == 1) {
          link.send(xfer::Type::kCancel, 0, idPayload(id));
          break;
        }
        if (seq == expected) {
          received.insert(received.end(), p, p + len);
          ++expected;
        }
        link.send(xfer::Type::kAck, seq, idPayload(id));
        break;
      case xfer::Type::kEnd: {
        endCrc = xfer::get32(p + 8);
        auto d = idPayload(id);
        const bool ok = xfer::get32(p + 4) == received.size() &&
                        endCrc == xfer::crc32(received.data(), received.size());
        d.push_back(ok ? 0 : 1);
        const char* name = "salvo.txt";
        d.insert(d.end(), name, name + strlen(name));
        link.send(xfer::Type::kDone, 0, d);
        done = true;
        break;
      }
      default:
        break;
    }
  }
};

// Runs the sender until it leaves the active states (or a step limit).
static void drive(xfer::Sender& sender, Link& link, MiniReceiver& rx, int steps = 2000) {
  for (int i = 0; i < steps && sender.active(); ++i) {
    sender.poll(0);
    rx.pump();
    link.clock += 10;
  }
  sender.poll(0);
}

static std::vector<uint8_t> pattern(size_t n) {
  std::vector<uint8_t> v(n);
  uint32_t x = 12345;
  for (auto& b : v) {
    x = x * 1103515245u + 12345u;
    b = static_cast<uint8_t>(x >> 16);
  }
  return v;
}

static void hello(Link& link) {
  const char* h = "TEMBED-RX\x01";
  link.send(xfer::Type::kHello, 0, std::vector<uint8_t>(h, h + 10));
}

static void testSender() {
  // Happy path: three blocks (the last one partial), HELLO before start.
  {
    Link link;
    link.file = pattern(xfer::kBlockSize * 2 + 100);
    xfer::Sender sender;
    sender.begin(link, "T-Embed AI");
    MiniReceiver rx(link);
    hello(link);
    sender.poll(0);
    assert(sender.receiverSeen() && link.fromDevice.size() == 1);  // HELLO_ACK
    assert(sender.start("dados.bin", static_cast<uint32_t>(link.file.size()), 7));
    assert(sender.state() == xfer::Sender::State::kOffered);  // recent hello: offered at once
    drive(sender, link, rx);
    assert(sender.state() == xfer::Sender::State::kDone);
    assert(rx.received == link.file && rx.done);
    assert(sender.bytesConfirmed() == link.file.size() && sender.retries() == 0);
    assert(std::string(sender.savedName().data(), sender.savedName().size()) == "salvo.txt");
  }
  // Waiting: the offer goes out only when a receiver says hello; a lost
  // block and a NAK are both recovered.
  {
    Link link;
    link.file = pattern(xfer::kBlockSize * 3);
    xfer::Sender sender;
    sender.begin(link, "T-Embed AI");
    MiniReceiver rx(link);
    rx.dropData = 1;
    rx.nakData = 2;
    assert(sender.start("a.txt", static_cast<uint32_t>(link.file.size()), 9));
    for (int i = 0; i < 50; ++i) {
      sender.poll(0);
      link.clock += 100;
    }
    assert(sender.state() == xfer::Sender::State::kWaitingReceiver && link.fromDevice.empty());
    hello(link);
    drive(sender, link, rx);
    assert(sender.state() == xfer::Sender::State::kDone && rx.received == link.file);
    assert(sender.retries() == 2);
  }
  // Empty file: OFFER, ACCEPT, END, DONE.
  {
    Link link;
    xfer::Sender sender;
    sender.begin(link, "T-Embed AI");
    MiniReceiver rx(link);
    hello(link);
    sender.poll(0);
    assert(sender.start("vazio.txt", 0, 1));
    drive(sender, link, rx);
    assert(sender.state() == xfer::Sender::State::kDone && rx.received.empty());
  }
  // Rejected offer.
  {
    Link link;
    link.file = pattern(10);
    xfer::Sender sender;
    sender.begin(link, "T-Embed AI");
    MiniReceiver rx(link);
    rx.reject = true;
    hello(link);
    sender.poll(0);
    sender.start("x.txt", 10, 2);
    drive(sender, link, rx);
    assert(sender.state() == xfer::Sender::State::kFailed);
    assert(strstr(sender.error(), "sem espaco") != nullptr);
  }
  // Receiver cancels midway.
  {
    Link link;
    link.file = pattern(xfer::kBlockSize * 3);
    xfer::Sender sender;
    sender.begin(link, "T-Embed AI");
    MiniReceiver rx(link);
    rx.cancelAt1 = true;
    hello(link);
    sender.poll(0);
    sender.start("x.bin", static_cast<uint32_t>(link.file.size()), 3);
    drive(sender, link, rx);
    assert(sender.state() == xfer::Sender::State::kCancelled);
  }
  // Receiver goes silent after the offer: retries, then fails and says why.
  {
    Link link;
    link.file = pattern(100);
    xfer::Sender sender;
    sender.begin(link, "T-Embed AI");
    MiniReceiver rx(link);
    rx.silent = true;
    hello(link);
    sender.poll(0);
    sender.start("x.bin", 100, 4);
    drive(sender, link, rx);
    assert(sender.state() == xfer::Sender::State::kFailed);
    assert(sender.retries() == xfer::Sender::kMaxRetries + 1);
  }
  // Device-side cancel sends CANCEL and stops.
  {
    Link link;
    link.file = pattern(xfer::kBlockSize * 4);
    xfer::Sender sender;
    sender.begin(link, "T-Embed AI");
    hello(link);
    sender.poll(0);
    sender.start("x.bin", static_cast<uint32_t>(link.file.size()), 5);
    sender.cancel("teste");
    assert(sender.state() == xfer::Sender::State::kCancelled && !sender.active());
    xfer::Decoder d;
    bool cancelSeen = false;
    for (const auto& f : link.fromDevice)
      for (uint8_t b : f)
        if (d.feed(b) && d.type() == xfer::Type::kCancel) cancelSeen = true;
    assert(cancelSeen);
  }
  // Read errors on the MicroSD fail the transfer instead of sending garbage.
  {
    Link link;
    link.file = pattern(50);
    xfer::Sender sender;
    sender.begin(link, "T-Embed AI");
    MiniReceiver rx(link);
    hello(link);
    sender.poll(0);
    sender.start("x.bin", 5000, 6);  // larger than the file: readFile fails
    drive(sender, link, rx);
    assert(sender.state() == xfer::Sender::State::kFailed);
  }
}

int main() {
  testAbnt2();
  testUs();
  testUsIntl();
  testConvert();
  testFrames();
  testSender();
  printf("usb tests OK\n");
  return 0;
}
