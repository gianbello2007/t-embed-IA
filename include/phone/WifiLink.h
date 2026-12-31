#pragma once

#include <Arduino.h>
#include <mbedtls/gcm.h>

#include "phone/Session.h"

namespace phone {

// The fast lane for files: one TCP connection on the local network.
//
// It exists only on request: over the encrypted Bluetooth link the board
// gives the phone its address, a port that is open for a few seconds and a
// key used once.  Each record is
//
//   length u16 | AES-256-GCM of the frames | tag (16 bytes)
//
// with the direction and a counter as nonce, so nobody else on the network
// can read, change, repeat or connect.  Phone task only.
class WifiLink : public Pipe {
 public:
  static constexpr size_t kRecord = 4096;  // plain bytes per record
  static constexpr size_t kTag = 16;
  static constexpr uint32_t kOfferMs = 15000;

  ~WifiLink() override { close(); }
  // Opens the port; `ip` is the board's.  Ends what was open before.
  bool offer(const uint8_t ip[4], WifiOffer& out, const char*& why);
  // True once, when the phone has connected.
  bool poll();
  bool waiting() const { return listener_ >= 0; }

  bool open() const override { return socket_ >= 0; }
  size_t read(uint8_t* out, size_t size) override;
  bool write(const uint8_t* data, size_t size) override;
  void close() override;
  size_t chunk() const override { return kRecord - kHeader; }
  uint32_t window() const override { return 65536; }

 private:
  enum : uint8_t { kFromPhone = 1, kFromBoard = 2 };
  static void nonce(uint8_t out[12], uint8_t direction, uint32_t counter);
  bool sendAll(const uint8_t* data, size_t size);
  void stopListening();

  int listener_{-1};
  int socket_{-1};
  uint32_t offeredAt_{0};
  mbedtls_gcm_context gcm_;
  bool keyed_{false};
  uint32_t sent_{0};
  uint32_t received_{0};
  uint8_t* in_{nullptr};  // a record being received
  size_t inUsed_{0};
  uint8_t* plain_{nullptr};  // opened, not read yet
  size_t plainSize_{0};
  size_t plainAt_{0};
  uint8_t* out_{nullptr};
};

}  // namespace phone
