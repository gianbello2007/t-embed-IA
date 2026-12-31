#include "net/HttpsClient.h"

#include <WiFi.h>
#include <esp_heap_caps.h>
#include <esp_random.h>

#include "core/Psram.h"
#include "core/Version.h"
#include "hardware/SpiBus.h"
#include "net/TlsError.h"

namespace {
const uint8_t* gBundle = nullptr;

constexpr char kBase64[] = "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789+/";

class SocketSink : public BodySink {
 public:
  SocketSink(WiFiClientSecure& client, const std::atomic<bool>* cancel)
      : client_(client), cancel_(cancel) {}
  using BodySink::write;
  bool counting() const override { return false; }
  void write(const char* data, size_t length) override {
    while (length > 0 && !failed_) {
      const size_t take = min(length, sizeof(buffer_) - used_);
      memcpy(buffer_ + used_, data, take);
      used_ += take;
      data += take;
      length -= take;
      if (used_ == sizeof(buffer_)) flush();
    }
  }
  void flush() {
    if (used_ == 0 || failed_) return;
    if (cancel_ != nullptr && cancel_->load()) {
      fail("cancelado");
      return;
    }
    size_t offset = 0;
    while (offset < used_) {
      const size_t written = client_.write(buffer_ + offset, used_ - offset);
      if (written == 0) {
        fail("conexão perdida ao enviar");
        return;
      }
      offset += written;
    }
    sent += used_;
    used_ = 0;
  }
  size_t sent{0};

 private:
  WiFiClientSecure& client_;
  const std::atomic<bool>* cancel_;
  uint8_t buffer_[1400];
  size_t used_{0};
};

bool startsWithIgnoreCase(const String& text, const char* prefix) {
  const size_t length = strlen(prefix);
  return text.length() >= length && strncasecmp(text.c_str(), prefix, length) == 0;
}

}  // namespace

// -------------------------------------------------------------- HttpsClient

void HttpsClient::setBundle(const uint8_t* bundle) {
  gBundle = bundle;
}

void HttpsClient::setError(const char* text) {
  if (error_.length() == 0) error_ = text;
}

void HttpsClient::begin(uint32_t idleTimeoutMs) {
  close();
  error_ = "";
  status_ = 0;
  contentType_ = "";
  chunked_ = false;
  remaining_ = -1;
  chunkLeft_ = 0;
  bodyDone_ = false;
  bytesSent_ = 0;
  pendingStart_ = pendingEnd_ = 0;
  bodyStart_ = bodyEnd_ = 0;
  idleTimeoutMs_ = idleTimeoutMs;
}

bool HttpsClient::connect(const char* host) {
  if (gBundle == nullptr) {
    setError("certificados raiz ausentes no firmware");
    return false;
  }
  if (cancelled()) {
    setError("cancelado");
    return false;
  }

  // The name first: a failed lookup leaves WiFiClientSecure's last error
  // from an earlier connection, which would explain nothing.
  IPAddress address;
  if (!WiFi.hostByName(host, address)) {
    error_ = String("servidor não encontrado (DNS) · ") + host;
    Serial.printf("HTTPS: DNS de %s falhou\n", host);
    return false;
  }

  client_.setCACertBundle(gBundle);
  client_.setHandshakeTimeout(20);
  client_.setTimeout(max<uint32_t>(5, idleTimeoutMs_ / 1000));
  if (!client_.connect(host, 443, 15000)) {
    char detail[128] = "";
    const int code = client_.lastError(detail, sizeof(detail));
    // The reason comes first so the screen's two lines show it; the full
    // mbedTLS text and the memory go to the serial log.
    const char* reason = net::tlsReason(code);
    char fallback[32];
    if (reason == nullptr) {
      snprintf(fallback, sizeof(fallback), "erro TLS -0x%04X", static_cast<unsigned>(-code));
      reason = fallback;
    }
    error_ = String(reason) + " · " + host;
    Serial.printf("HTTPS: %s:443 falhou: %s (%d); memória interna %u KB livres, maior bloco %u KB\n", host,
                  detail[0] != '\0' ? detail : "sem detalhe", code,
                  static_cast<unsigned>(heap_caps_get_free_size(MALLOC_CAP_INTERNAL) / 1024),
                  static_cast<unsigned>(heap_caps_get_largest_free_block(MALLOC_CAP_INTERNAL) / 1024));
    client_.stop();
    return false;
  }
  return true;
}

bool HttpsClient::sendHead(const char* method, const char* host, const String& path, const HttpHeader* headers,
                           size_t headerCount, const String& extra) {
  String head;
  head.reserve(704 + headerCount * 64);
  head += method;
  head += ' ';
  head += path;
  head += " HTTP/1.1\r\nHost: ";
  head += host;
  head += "\r\nUser-Agent: T-Embed-AI/";
  head += kFirmwareVersion;
  head += "\r\n";
  for (size_t i = 0; i < headerCount; ++i) {
    head += headers[i].name;
    head += ": ";
    head += headers[i].value;
    head += "\r\n";
  }
  head += extra;
  head += "\r\n";
  const size_t headLength = head.length();
  const size_t written = client_.write(reinterpret_cast<const uint8_t*>(head.c_str()), headLength);
  // The header block carries the API key: wipe it before freeing.
  memset(const_cast<char*>(head.c_str()), 0, headLength);
  if (written != headLength) {
    setError("conexão perdida ao enviar");
    close();
    return false;
  }
  return true;
}

bool HttpsClient::request(const char* method, const char* host, const String& path,
                          const HttpHeader* headers, size_t headerCount, const BodyWriter& body,
                          uint32_t idleTimeoutMs) {
  begin(idleTimeoutMs);
  CountingSink counter;
  counter.setBus(bus_);
  if (body) body(counter);
  if (counter.failed()) {
    setError(counter.failure());
    return false;
  }
  if (!connect(host)) return false;
  String extra = "Accept-Encoding: identity\r\nConnection: close\r\n";
  if (body) {
    extra += "Content-Length: ";
    extra += String(static_cast<unsigned long>(counter.total));
    extra += "\r\n";
  }
  if (!sendHead(method, host, path, headers, headerCount, extra)) return false;

  if (body) {
    SocketSink sink(client_, cancel_);
    sink.setBus(bus_);
    body(sink);
    sink.flush();
    bytesSent_ = sink.sent;
    if (sink.failed()) {
      setError(sink.failure());
      close();
      return false;
    }
    if (sink.sent != counter.total) {
      setError("tamanho do corpo divergiu");
      close();
      return false;
    }
  }
  if (!readHeaders()) {
    close();
    return false;
  }
  return true;
}

bool HttpsClient::upgrade(const char* host, const String& path, const HttpHeader* headers, size_t headerCount,
                          uint32_t idleTimeoutMs) {
  begin(idleTimeoutMs);
  if (!connect(host)) return false;
  // The key only proves that the server speaks WebSocket; TLS already proved
  // who it is, so the matching Sec-WebSocket-Accept is not checked.
  uint8_t nonce[16];
  esp_fill_random(nonce, sizeof(nonce));
  char key[25];
  size_t used = 0;
  for (size_t i = 0; i < sizeof(nonce); i += 3) {
    const uint32_t v = nonce[i] << 16 | (i + 1 < sizeof(nonce) ? nonce[i + 1] << 8 | nonce[i + 2] : 0);
    key[used++] = kBase64[v >> 18];
    key[used++] = kBase64[v >> 12 & 63];
    key[used++] = i + 1 < sizeof(nonce) ? kBase64[v >> 6 & 63] : '=';
    key[used++] = i + 1 < sizeof(nonce) ? kBase64[v & 63] : '=';
  }
  key[used] = '\0';
  String extra = "Connection: Upgrade\r\nUpgrade: websocket\r\nSec-WebSocket-Version: 13\r\nSec-WebSocket-Key: ";
  extra += key;
  extra += "\r\n";
  if (!sendHead("GET", host, path, headers, headerCount, extra)) return false;
  if (!readHeaders()) {
    close();
    return false;
  }
  return status_ == 101;
}

int HttpsClient::rawRead(uint8_t* buffer, size_t size) {
  if (pendingStart_ < pendingEnd_) return rawData(buffer, size);
  const int available = client_.available();
  if (available > 0) {
    const int n = client_.read(buffer, min(size, static_cast<size_t>(available)));
    return n > 0 ? n : 0;
  }
  return client_.connected() ? 0 : -1;
}

bool HttpsClient::rawWrite(const uint8_t* data, size_t length) {
  size_t offset = 0;
  while (offset < length) {
    const size_t written = client_.write(data + offset, length - offset);
    if (written == 0) {
      setError("conexão perdida ao enviar");
      return false;
    }
    offset += written;
  }
  return true;
}

int HttpsClient::socketRead(uint8_t* buffer, size_t size) {
  const uint32_t start = millis();
  while (true) {
    if (cancelled()) {
      setError("cancelado");
      return -1;
    }
    const int available = client_.available();
    if (available > 0) {
      const int n = client_.read(buffer, min(size, static_cast<size_t>(available)));
      if (n > 0) return n;
    } else if (!client_.connected()) {
      return 0;
    }
    if (millis() - start > idleTimeoutMs_) {
      setError("tempo esgotado esperando o servidor");
      return -1;
    }
    vTaskDelay(pdMS_TO_TICKS(5));
  }
}

int HttpsClient::rawData(uint8_t* buffer, size_t size) {
  if (pendingStart_ < pendingEnd_) {
    const size_t take = min(size, pendingEnd_ - pendingStart_);
    memcpy(buffer, pending_ + pendingStart_, take);
    pendingStart_ += take;
    return static_cast<int>(take);
  }
  return socketRead(buffer, size);
}

bool HttpsClient::rawLine(String& line, size_t maxLength) {
  line = "";
  while (true) {
    if (pendingStart_ >= pendingEnd_) {
      const int n = socketRead(pending_, sizeof(pending_));
      if (n <= 0) return false;
      pendingStart_ = 0;
      pendingEnd_ = static_cast<size_t>(n);
    }
    const char c = static_cast<char>(pending_[pendingStart_++]);
    if (c == '\n') {
      if (line.length() > 0 && line[line.length() - 1] == '\r') line.remove(line.length() - 1);
      return true;
    }
    if (line.length() < maxLength) line += c;
  }
}

bool HttpsClient::readHeaders() {
  String line;
  while (true) {
    if (!rawLine(line, 256)) {
      setError("o servidor fechou a conexão sem responder");
      return false;
    }
    if (!line.startsWith("HTTP/")) {
      setError("resposta HTTP inválida");
      return false;
    }
    const int space = line.indexOf(' ');
    status_ = space > 0 ? line.substring(space + 1).toInt() : 0;
    // Skip headers of interim 1xx responses.
    while (rawLine(line, 1024) && line.length() > 0) {
      if (status_ >= 200) {
        if (startsWithIgnoreCase(line, "transfer-encoding:") && line.indexOf("chunked") > 0) {
          chunked_ = true;
        } else if (startsWithIgnoreCase(line, "content-length:")) {
          remaining_ = atoll(line.c_str() + 15);
        } else if (startsWithIgnoreCase(line, "content-type:")) {
          contentType_ = line.substring(13);
          contentType_.trim();
        }
      }
    }
    if (status_ >= 200 || status_ == 101) break;
  }
  if (status_ == 204 || status_ == 304) bodyDone_ = true;
  return status_ > 0;
}

int HttpsClient::read(uint8_t* buffer, size_t size) {
  if (bodyStart_ < bodyEnd_) {
    const size_t take = min(size, bodyEnd_ - bodyStart_);
    memcpy(buffer, bodyBuffer_ + bodyStart_, take);
    bodyStart_ += take;
    return static_cast<int>(take);
  }
  if (bodyDone_) return 0;
  if (chunked_) {
    if (chunkLeft_ == 0) {
      String line;
      if (!rawLine(line, 80)) {
        setError("resposta interrompida");
        return -1;
      }
      chunkLeft_ = strtoll(line.c_str(), nullptr, 16);
      if (chunkLeft_ <= 0) {
        while (rawLine(line, 256) && line.length() > 0) {
        }
        bodyDone_ = true;
        return 0;
      }
    }
    const int n = rawData(buffer, static_cast<size_t>(min<int64_t>(size, chunkLeft_)));
    if (n <= 0) {
      setError("resposta interrompida");
      return -1;
    }
    chunkLeft_ -= n;
    if (chunkLeft_ == 0) {
      String crlf;
      rawLine(crlf, 4);
    }
    return n;
  }
  if (remaining_ == 0) {
    bodyDone_ = true;
    return 0;
  }
  const size_t want = remaining_ > 0 ? static_cast<size_t>(min<int64_t>(size, remaining_)) : size;
  const int n = rawData(buffer, want);
  if (n == 0) {
    bodyDone_ = true;
    if (remaining_ > 0) {
      setError("resposta interrompida");
      return -1;
    }
    return 0;
  }
  if (n > 0 && remaining_ > 0) remaining_ -= n;
  return n;
}

int HttpsClient::bodyByte() {
  if (bodyStart_ >= bodyEnd_) {
    uint8_t chunk[sizeof(bodyBuffer_)];
    const int n = read(chunk, sizeof(chunk));
    if (n <= 0) return -1;
    memcpy(bodyBuffer_, chunk, static_cast<size_t>(n));
    bodyStart_ = 0;
    bodyEnd_ = static_cast<size_t>(n);
  }
  return bodyBuffer_[bodyStart_++];
}

bool HttpsClient::readLine(PString& line, size_t maxLength) {
  line.clear();
  bool any = false;
  while (true) {
    const int c = bodyByte();
    if (c < 0) return any;
    any = true;
    if (c == '\n') {
      if (!line.empty() && line.back() == '\r') line.pop_back();
      return true;
    }
    if (line.size() < maxLength) line += static_cast<char>(c);
  }
}

String HttpsClient::readAll(size_t maxBytes) {
  String out;
  uint8_t chunk[256];
  while (out.length() < maxBytes) {
    const int n = read(chunk, min(sizeof(chunk), maxBytes - out.length()));
    if (n <= 0) break;
    out.concat(reinterpret_cast<const char*>(chunk), static_cast<unsigned int>(n));
  }
  return out;
}

void HttpsClient::close() {
  client_.stop();
  pendingStart_ = pendingEnd_ = 0;
  bodyStart_ = bodyEnd_ = 0;
}

int HttpsClient::BodyStream::available() {
  if (peeked_ >= 0) return 1;
  peeked_ = owner_.bodyByte();
  return peeked_ >= 0 ? 1 : 0;
}

int HttpsClient::BodyStream::read() {
  if (peeked_ >= 0) {
    const int c = peeked_;
    peeked_ = -1;
    return c;
  }
  return owner_.bodyByte();
}

int HttpsClient::BodyStream::peek() {
  if (peeked_ < 0) peeked_ = owner_.bodyByte();
  return peeked_;
}
