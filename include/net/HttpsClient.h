#pragma once

#include <Arduino.h>
#include <WiFiClientSecure.h>

#include <atomic>
#include <functional>

#include "core/Psram.h"

class SpiBus;

// Destination of a request body.  Bodies are produced twice: once with
// counting() == true to compute Content-Length (nothing is read or sent),
// then for real.  Large parts (base64 of a file) are streamed from the
// MicroSD in small chunks, so a request never has to fit in RAM.
class BodySink {
 public:
  virtual ~BodySink() = default;
  virtual bool counting() const = 0;
  virtual void write(const char* data, size_t length) = 0;
  void write(const char* text) { write(text, strlen(text)); }
  void write(const String& text) { write(text.c_str(), text.length()); }

  // JSON string literal (with quotes).  Invalid UTF-8 becomes U+FFFD.
  void jsonString(const char* text, size_t length);
  void jsonString(const char* text) { jsonString(text, strlen(text)); }
  void jsonString(const String& text) { jsonString(text.c_str(), text.length()); }
  void base64(const uint8_t* data, size_t length);
  // Base64 of a whole file on the MicroSD.  `expectedSize` must be the size
  // the counting pass used; a file that changed in between fails the body.
  void base64File(const char* path, size_t expectedSize);
  // The UTF-8 text of a file, escaped as a JSON string (with quotes).
  void jsonFile(const char* path, size_t expectedSize);

  bool failed() const { return failed_; }
  const char* failure() const { return failure_; }
  void setBus(SpiBus* bus) { bus_ = bus; }

 protected:
  void fail(const char* why) {
    if (!failed_) failure_ = why;
    failed_ = true;
  }
  SpiBus* bus_{nullptr};
  bool failed_{false};
  const char* failure_{""};

 private:
  void base64Chunk(const uint8_t* data, size_t length, bool final);
  uint8_t carry_[3]{};
  uint8_t carryLength_{0};
};

// Counting pass: measures a body without reading files or sending anything.
class CountingSink : public BodySink {
 public:
  using BodySink::write;
  bool counting() const override { return true; }
  // `data` may be null: only the length matters here.
  void write(const char*, size_t length) override { total += length; }
  size_t total{0};
};

struct HttpHeader {
  const char* name;
  String value;
};

// Minimal HTTPS/1.1 client for the AI providers: certificate-verified TLS
// (Mozilla root bundle embedded in the firmware), streamed request bodies,
// chunked transfer decoding and line reading for server-sent events.  Every
// wait checks a cancel flag and an idle timeout.
class HttpsClient {
 public:
  using BodyWriter = std::function<void(BodySink&)>;

  static void setBundle(const uint8_t* bundle);

  void setBus(SpiBus* bus) { bus_ = bus; }
  void setCancelFlag(const std::atomic<bool>* cancel) { cancel_ = cancel; }

  // Connects, sends the request and reads the status line and headers.
  // Returns false on network/TLS failure (see error()); HTTP errors return
  // true with status() >= 400 and the body still readable.
  bool request(const char* method, const char* host, const String& path,
               const HttpHeader* headers, size_t headerCount, const BodyWriter& body,
               uint32_t idleTimeoutMs);

  // Opens a WebSocket: true once the server has switched protocols.  False
  // with status() != 0 when it answered something else (body readable).  From
  // then on the connection carries raw bytes, both ways.
  bool upgrade(const char* host, const String& path, const HttpHeader* headers, size_t headerCount,
               uint32_t idleTimeoutMs);
  // Bytes already here (0 when none), -1 when the connection is closed.
  int rawRead(uint8_t* buffer, size_t size);
  bool rawWrite(const uint8_t* data, size_t length);

  int status() const { return status_; }
  const String& error() const { return error_; }
  const String& contentType() const { return contentType_; }
  size_t bytesSent() const { return bytesSent_; }

  // Body reading, de-chunked.  read() returns >0 bytes, 0 at the end of the
  // body, -1 on error, timeout or cancel.
  int read(uint8_t* buffer, size_t size);
  // One line without CR/LF.  False at the end of the body or on error.
  bool readLine(PString& line, size_t maxLength);
  // Up to maxBytes of the remaining body (error responses, small JSON).
  String readAll(size_t maxBytes);
  void close();

  // Arduino Stream view of the body, for ArduinoJson's streaming parser.
  Stream& body() { return stream_; }

 private:
  class BodyStream : public Stream {
   public:
    explicit BodyStream(HttpsClient& owner) : owner_(owner) {}
    int available() override;
    int read() override;
    int peek() override;
    size_t write(uint8_t) override { return 0; }
    void flush() override {}

   private:
    HttpsClient& owner_;
    int peeked_{-1};
  };

  bool cancelled() const { return cancel_ != nullptr && cancel_->load(); }
  int socketRead(uint8_t* buffer, size_t size);  // waits for data; 0 = closed
  int rawData(uint8_t* buffer, size_t size);     // pending bytes first, then socket
  bool rawLine(String& line, size_t maxLength);
  int bodyByte();                                 // buffered de-chunked byte, -1 at end/error
  void begin(uint32_t idleTimeoutMs);
  bool connect(const char* host);
  bool sendHead(const char* method, const char* host, const String& path, const HttpHeader* headers,
                size_t headerCount, const String& extra);
  bool readHeaders();
  void setError(const char* text);

  WiFiClientSecure client_;
  SpiBus* bus_{nullptr};
  const std::atomic<bool>* cancel_{nullptr};
  uint32_t idleTimeoutMs_{30000};
  int status_{0};
  String error_;
  String contentType_;
  bool chunked_{false};
  int64_t remaining_{-1};  // bytes left in the body (-1 = until close)
  int64_t chunkLeft_{0};
  bool bodyDone_{false};
  size_t bytesSent_{0};
  uint8_t pending_[512];   // raw socket bytes
  size_t pendingStart_{0};
  size_t pendingEnd_{0};
  uint8_t bodyBuffer_[512];  // de-chunked body bytes
  size_t bodyStart_{0};
  size_t bodyEnd_{0};
  BodyStream stream_{*this};
};
