// Host simulator of the board's side of the USB file transfer.
//
// Runs the firmware's xfer::Sender over stdin/stdout, so the real Python
// receiver (tools/tembed_receiver.py) can be tested end to end without the
// board.  Faults can be injected on both directions of the "cable".
//
//   cdc_sim [--timeout MS] [--drop-out N] [--corrupt-out N] [--corrupt-in N]
//           [--cancel-after BYTES] FILE...
//
// --drop-out N     drops every Nth frame sent by the board
// --corrupt-out N  flips one bit in every Nth frame sent by the board
// --corrupt-in N   flips one bit in every Nth byte received from the computer
// --cancel-after B cancels on the board once B bytes are confirmed
// --voice MODE     sends each FILE as a voice command and follows it like the
//                  board does; MODE answers its question: yes, no, or cancel
//                  (cancels as soon as the speech is being recognised)
// --task           with --voice: each FILE is a request of the AI instead; the
//                  data that comes back is printed before the state it is for:
//                    DATA <kind> <bytes> <crc32>
//                  and saved as FILE.<n>
// Results go to stderr, one tab-separated line per file:
//   RESULT <name> <state> <saved> <retries> <error>
// and, for voice commands, one line per state shown on the board:
//   VOICE <stage> <step>/<total> <heard> <detail>
#include <fcntl.h>
#include <poll.h>
#include <unistd.h>

#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <string>
#include <vector>

#include "usb/TransferProtocol.h"
#include "usb/VoiceLink.h"

namespace {

struct Options {
  uint32_t timeoutMs{300};
  long dropOut{0};
  long corruptOut{0};
  long corruptIn{0};
  long cancelAfter{-1};
  std::string voice;
  bool task{false};
  std::vector<std::string> files;
};

struct PipeIo : xfer::Sender::Io {
  const Options& options;
  FILE* file{nullptr};
  long framesOut{0};
  long bytesIn{0};
  bool closed{false};
  std::chrono::steady_clock::time_point start{std::chrono::steady_clock::now()};

  explicit PipeIo(const Options& o) : options(o) {}

  size_t write(const uint8_t* data, size_t length) override {
    ++framesOut;
    if (options.dropOut > 0 && framesOut % options.dropOut == 0) return length;
    std::vector<uint8_t> copy(data, data + length);
    if (options.corruptOut > 0 && framesOut % options.corruptOut == 0) copy[length / 2] ^= 0x10;
    size_t done = 0;
    while (done < length) {
      const ssize_t n = ::write(1, copy.data() + done, length - done);
      if (n <= 0) {
        closed = true;
        return done;
      }
      done += static_cast<size_t>(n);
    }
    return length;
  }

  size_t read(uint8_t* out, size_t length) override {
    pollfd p{0, POLLIN, 0};
    if (::poll(&p, 1, 0) <= 0 || !(p.revents & (POLLIN | POLLHUP))) return 0;
    const ssize_t n = ::read(0, out, length);
    if (n <= 0) {
      closed = true;
      return 0;
    }
    for (ssize_t i = 0; i < n; ++i) {
      ++bytesIn;
      if (options.corruptIn > 0 && bytesIn % options.corruptIn == 0) out[i] ^= 0x04;
    }
    return static_cast<size_t>(n);
  }

  uint32_t now() override {
    return static_cast<uint32_t>(
        std::chrono::duration_cast<std::chrono::milliseconds>(std::chrono::steady_clock::now() - start).count());
  }

  size_t readFile(uint32_t offset, uint8_t* out, size_t length) override {
    if (file == nullptr || fseek(file, static_cast<long>(offset), SEEK_SET) != 0) return 0;
    return fread(out, 1, length, file);
  }
};

const char* stateName(xfer::Sender::State state) {
  switch (state) {
    case xfer::Sender::State::kDone: return "done";
    case xfer::Sender::State::kFailed: return "failed";
    case xfer::Sender::State::kCancelled: return "cancelled";
    default: return "active";
  }
}

// Follows one voice command to its end, as UsbService and PcVoiceApp do.
void followVoice(xfer::Sender& sender, voice::Link& link, PipeIo& io, const std::string& mode,
                 const std::string& path) {
  uint32_t shown = 0;
  int received = 0;
  const uint32_t began = io.now();
  while (!io.closed && io.now() - began < 30000) {
    pollfd p{0, POLLIN, 0};
    ::poll(&p, 1, 5);
    sender.poll(0);
    link.tick();
    if (link.version() == shown) continue;
    shown = link.version();
    const voice::Status& s = link.status();
    if (s.stage == voice::Stage::kNone) continue;
    voice::DataKind kind;
    PString data;
    if (link.takeData(kind, data)) {
      fprintf(stderr, "DATA\t%d\t%zu\t%08x\n", static_cast<int>(kind), data.size(),
              static_cast<unsigned>(xfer::crc32(reinterpret_cast<const uint8_t*>(data.data()), data.size())));
      FILE* out = fopen((path + "." + std::to_string(++received)).c_str(), "wb");
      if (out != nullptr) {
        fwrite(data.data(), 1, data.size(), out);
        fclose(out);
      }
    }
    fprintf(stderr, "VOICE\t%d\t%u/%u\t%s\t%s\n", static_cast<int>(s.stage), s.step, s.total, s.heard, s.detail);
    if (s.stage == voice::Stage::kConfirm) link.reply(mode == "yes");
    if (s.stage == voice::Stage::kTranscribing && mode == "cancel") link.reply(false);
    if (voice::finished(s.stage)) break;
  }
  // Keep answering for a moment: the assistant repeats what we do not confirm.
  for (const uint32_t end = io.now() + 300; io.now() < end && !io.closed;) {
    pollfd p{0, POLLIN, 0};
    ::poll(&p, 1, 5);
    sender.poll(0);
  }
}

}  // namespace

int main(int argc, char** argv) {
  Options options;
  for (int i = 1; i < argc; ++i) {
    const std::string arg = argv[i];
    auto value = [&]() { return i + 1 < argc ? atol(argv[++i]) : 0L; };
    if (arg == "--timeout") {
      options.timeoutMs = static_cast<uint32_t>(value());
    } else if (arg == "--drop-out") {
      options.dropOut = value();
    } else if (arg == "--corrupt-out") {
      options.corruptOut = value();
    } else if (arg == "--corrupt-in") {
      options.corruptIn = value();
    } else if (arg == "--cancel-after") {
      options.cancelAfter = value();
    } else if (arg == "--voice" && i + 1 < argc) {
      options.voice = argv[++i];
    } else if (arg == "--task") {
      options.task = true;
    } else {
      options.files.push_back(arg);
    }
  }
  if (options.files.empty()) {
    fprintf(stderr, "usage: cdc_sim [options] FILE...\n");
    return 2;
  }

  PipeIo io(options);
  static xfer::Sender sender;  // ~12 KB of buffers: keep it off the stack
  sender.begin(io, "T-Embed AI (simulador)");
  sender.setTimeout(options.timeoutMs);

  static voice::Link link;
  link.begin(sender, io);

  int failures = 0;
  uint32_t id = 0x51A70000;
  for (const std::string& path : options.files) {
    io.file = fopen(path.c_str(), "rb");
    if (io.file == nullptr) {
      fprintf(stderr, "RESULT\t%s\tmissing\t-\t0\t\n", path.c_str());
      ++failures;
      continue;
    }
    fseek(io.file, 0, SEEK_END);
    const long size = ftell(io.file);
    const size_t slash = path.find_last_of('/');
    const std::string name = slash == std::string::npos ? path : path.substr(slash + 1);
    ++id;
    if (!options.voice.empty()) link.open(id);
    sender.start(name.c_str(), static_cast<uint32_t>(size), id,
                 options.voice.empty() ? xfer::Type::kOffer
                 : options.task        ? xfer::Type::kTaskOffer
                                       : xfer::Type::kVoiceOffer);
    const uint32_t began = io.now();
    while (sender.active() && !io.closed) {
      pollfd p{0, POLLIN, 0};
      ::poll(&p, 1, 5);
      sender.poll(0);
      if (options.cancelAfter >= 0 && sender.bytesConfirmed() >= static_cast<uint32_t>(options.cancelAfter) &&
          sender.state() == xfer::Sender::State::kSending) {
        sender.cancel("teste de cancelamento");
      }
      if (io.now() - began > 60000) sender.cancel("tempo esgotado no simulador");
    }
    fclose(io.file);
    io.file = nullptr;
    const auto& saved = sender.savedName();
    fprintf(stderr, "RESULT\t%s\t%s\t%s\t%u\t%s\n", name.c_str(), stateName(sender.state()),
            saved.empty() ? "-" : std::string(saved.data(), saved.size()).c_str(), sender.retries(),
            sender.error()[0] ? sender.error() : "");
    if (sender.state() != xfer::Sender::State::kDone) ++failures;
    if (!options.voice.empty() && sender.state() == xfer::Sender::State::kDone) {
      if (!sender.assistantSeen() || (options.task && !sender.assistantTasks())) ++failures;
      followVoice(sender, link, io, options.voice, path);
    }
    if (io.closed) break;
  }
  // Let the last DONE/CANCEL drain before closing the pipe.
  fflush(stdout);
  return failures == 0 ? 0 : 1;
}
