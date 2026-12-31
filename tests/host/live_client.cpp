// The board's side of a spoken conversation over a real TCP socket, for
// tests/host/test_live.py: one thread is the network task, this one is the
// interface (microphone in, speaker out).
#include <arpa/inet.h>
#include <netinet/tcp.h>
#include <poll.h>
#include <sys/socket.h>
#include <unistd.h>

#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <string>
#include <thread>
#include <vector>

#include "voice/LiveSession.h"

namespace {
using Clock = std::chrono::steady_clock;

class Socket : public voice::LiveTransport {
 public:
  explicit Socket(int fd) : fd_(fd) {}
  int read(uint8_t* buffer, size_t size, uint32_t waitMs) override {
    pollfd p{fd_, POLLIN, 0};
    if (poll(&p, 1, static_cast<int>(waitMs)) <= 0) return 0;
    const ssize_t n = recv(fd_, buffer, size, 0);
    return n > 0 ? static_cast<int>(n) : -1;
  }
  bool write(const uint8_t* data, size_t length) override {
    while (length > 0) {
      const ssize_t n = ::send(fd_, data, length, MSG_NOSIGNAL);
      if (n <= 0) return false;
      data += n;
      length -= static_cast<size_t>(n);
    }
    return true;
  }
  uint32_t now() override {
    return static_cast<uint32_t>(
        std::chrono::duration_cast<std::chrono::milliseconds>(Clock::now().time_since_epoch()).count());
  }
  void sleep(uint32_t ms) override { std::this_thread::sleep_for(std::chrono::milliseconds(ms)); }
  uint32_t random() override { return static_cast<uint32_t>(rand()); }

 private:
  int fd_;
};

int dial(int port) {
  const int fd = socket(AF_INET, SOCK_STREAM, 0);
  sockaddr_in to{};
  to.sin_family = AF_INET;
  to.sin_port = htons(static_cast<uint16_t>(port));
  to.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
  if (connect(fd, reinterpret_cast<sockaddr*>(&to), sizeof(to)) != 0) return -1;
  const std::string head =
      "GET /ws HTTP/1.1\r\nHost: localhost\r\nConnection: Upgrade\r\nUpgrade: websocket\r\n"
      "Sec-WebSocket-Version: 13\r\nSec-WebSocket-Key: AAAAAAAAAAAAAAAAAAAAAA==\r\n\r\n";
  if (send(fd, head.data(), head.size(), 0) < 0) return -1;
  std::string answer;
  char c;
  while (answer.find("\r\n\r\n") == std::string::npos && recv(fd, &c, 1, 0) == 1) answer += c;
  return answer.find(" 101 ") != std::string::npos ? fd : -1;
}
}  // namespace

int main(int argc, char** argv) {
  if (argc < 2) return 2;
  std::vector<uint8_t> speechMemory(1 << 16), micMemory(1 << 16);
  voice::PcmRing speech;
  speech.attach(speechMemory.data(), speechMemory.size());
  voice::LiveSession live(speech);
  live.begin(micMemory.data(), micMemory.size(), false);
  std::atomic<bool> cancel{false};
  std::atomic<bool> over{false};
  std::thread network([&]() {
    voice::LiveConfig config;
    config.model = "gemini-3.8-live";
    config.voice = "Kore";
    config.system = "Você é \"simpático\".\nFale pouco.";
    for (int connection = 0; connection < 2; ++connection) {
      const int fd = dial(atoi(argv[1]));
      if (fd < 0) break;
      Socket link(fd);
      const voice::LiveSession::End end = live.run(link, config, cancel);
      close(fd);
      printf("conexao %d terminou: %d\n", connection, static_cast<int>(end));
      if (end != voice::LiveSession::End::kReconnect) break;
    }
    over = true;
  });

  // One question per connection: a ramp goes up, the server's ramp comes back.
  PString heard, said;
  int16_t next = 0;
  uint64_t played = 0, wrong = 0;
  uint32_t asked = 0;
  int16_t expected = 0;
  while (!over.load()) {
    live.take(heard, said);
    PVector<voice::LiveCall> calls;
    uint32_t ticket = 0;
    if (live.takeCalls(calls, ticket)) {  // a picture larger than the socket's buffer goes first
      PVector<voice::LiveResult> results(1);
      results[0].id = calls[0].id;
      results[0].name = calls[0].name;
      results[0].text = calls[0].input;
      PVector<PString> pictures(1);
      pictures[0] = "{\"realtimeInput\":{\"video\":{\"mimeType\":\"image/jpeg\",\"data\":\"";
      pictures[0].append(400000, 'A');
      pictures[0] += "\"}}}";
      live.answerCalls(ticket, results, std::move(pictures));
    }
    if (live.ready() && asked == live.turns() && asked < 2) {
      std::vector<int16_t> mic(12000);
      for (int16_t& s : mic) s = next++;
      size_t sent = 0;
      while (sent < mic.size() && !over.load()) {
        sent += live.pushMic(mic.data() + sent, std::min<size_t>(500, mic.size() - sent));
        std::this_thread::sleep_for(std::chrono::milliseconds(2));
      }
      live.endUtterance();
      ++asked;
    }
    int16_t block[480];
    const size_t n = speech.read(block, sizeof(block)) / 2;
    for (size_t i = 0; i < n; ++i) wrong += block[i] != expected++;
    played += n;
    if (played >= 200000 && speech.available() == 0) cancel = true;
    std::this_thread::sleep_for(std::chrono::microseconds(500));
  }
  network.join();
  live.take(heard, said);
  printf("ouvido: %s\ndito: %s\ntocado: %llu errado: %llu turnos: %u\n", heard.c_str(), said.c_str(),
         static_cast<unsigned long long>(played), static_cast<unsigned long long>(wrong), live.turns());
  return 0;
}
