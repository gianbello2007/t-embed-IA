#include "voice/LiveSession.h"

#include <cstring>

namespace voice {
namespace {
constexpr uint32_t kSetupTimeoutMs = 15000;
constexpr uint32_t kPingAfterMs = 15000;
constexpr uint32_t kLostAfterMs = 35000;
constexpr size_t kReadBlock = 2048;

bool contains(const PString& text, const char* needle) { return text.find(needle) != PString::npos; }
}  // namespace

// ---------------------------------------------------------------- speech

void SpeechSink::feed(const char* base64, size_t length, bool last, const Wait& wait) {
  uint8_t bytes[768 + 3];
  while (length > 0) {
    const size_t take = length < 1024 ? length : 1024;
    size_t n = decoder_.feed(base64, take, bytes);
    base64 += take;
    length -= take;
    const uint8_t* data = bytes;
    // Raw PCM is what streams carry; a WAV header would be a click.
    if (position_ == 0 && n >= 4 && memcmp(bytes, "RIFF", 4) == 0) skip_ = 44;
    position_ += n;
    if (skip_ > 0) {
      const size_t drop = n < skip_ ? n : skip_;
      skip_ -= drop;
      data += drop;
      n -= drop;
    }
    while (n > 0) {
      const size_t written = ring_.write(data, n);
      total_ += written;
      data += written;
      n -= written;
      if (n > 0 && !wait()) return;
    }
  }
  if (last) decoder_.reset();
}

// ------------------------------------------------------------- interface

void LiveSession::begin(uint8_t* micMemory, size_t micCapacity, bool resume) {
  mic_.attach(micMemory, micCapacity);
  heard_.clear();
  said_.clear();
  ready_ = false;
  turnOpen_ = false;
  flushMic_ = false;
  turns_ = 0;
  interruptions_ = 0;
  skipId_ = 0;
  voidCalls();
  if (!resume) handle_.clear();
}

void LiveSession::skipAnswer() {
  // The id first: when the answer ends in between, the old id skips nothing.
  const uint32_t id = turnId_.load();
  if (turnOpen_.load()) skipId_ = id;
  speech_.drop();
}

bool LiveSession::take(PString& heard, PString& said) {
  std::lock_guard<std::mutex> guard(lock_);
  if (heard_.empty() && said_.empty()) return false;
  heard += heard_;
  said += said_;
  heard_.clear();
  said_.clear();
  return true;
}

bool LiveSession::takeCalls(PVector<LiveCall>& calls, uint32_t& ticket) {
  if (!callsWaiting_.load()) return false;
  std::lock_guard<std::mutex> guard(lock_);
  calls.clear();
  calls.swap(calls_);
  ticket = ticket_.load();
  callsWaiting_ = false;
  return !calls.empty();
}

void LiveSession::answerCalls(uint32_t ticket, const PVector<LiveResult>& results, PVector<PString>&& before) {
  PString answer;
  buildToolResponse(answer, results);
  std::lock_guard<std::mutex> guard(lock_);
  if (ticket != ticket_.load()) return;
  for (PString& message : before) outbox_.push_back(std::move(message));
  outbox_.push_back(std::move(answer));
  outboxFull_ = true;
}

void LiveSession::voidCalls() {
  std::lock_guard<std::mutex> guard(lock_);
  calls_.clear();
  outbox_.clear();
  callsWaiting_ = false;
  outboxFull_ = false;
  owing_ = false;
  ++ticket_;
}

// --------------------------------------------------------------- network

void LiveSession::buildSetup(PString& out, const LiveConfig& config, const PString& handle) {
  PString model("models/");
  model += config.model;
  out.assign("{\"setup\":{\"model\":");
  appendJson(out, model.c_str());
  out += ",\"generationConfig\":{\"responseModalities\":[\"AUDIO\"],\"speechConfig\":{\"voiceConfig\":"
         "{\"prebuiltVoiceConfig\":{\"voiceName\":";
  appendJson(out, config.voice);
  out += "}}}},\"systemInstruction\":{\"parts\":[{\"text\":";
  appendJson(out, config.system.c_str());
  out += "}]}";
  if (!config.tools.empty()) {
    out += ",\"tools\":";
    out += config.tools;
  }
  out += ",\"realtimeInputConfig\":{\"automaticActivityDetection\":{\"silenceDurationMs\":700}},"
         "\"inputAudioTranscription\":{},\"outputAudioTranscription\":{},"
         "\"contextWindowCompression\":{\"slidingWindow\":{}},\"sessionResumption\":{";
  if (!handle.empty()) {
    out += "\"handle\":";
    appendJson(out, handle.c_str());
  }
  out += "}}}";
}

void LiveSession::buildToolResponse(PString& out, const PVector<LiveResult>& results) {
  out.assign("{\"toolResponse\":{\"functionResponses\":[");
  for (size_t i = 0; i < results.size(); ++i) {
    const LiveResult& r = results[i];
    out += i > 0 ? ",{\"id\":" : "{\"id\":";
    appendJson(out, r.id.c_str());
    out += ",\"name\":";
    appendJson(out, r.name.c_str());
    out += r.failed ? ",\"response\":{\"error\":" : ",\"response\":{\"result\":";
    appendJson(out, r.text.c_str());
    out += "}}";
  }
  out += "]}}";
}

bool LiveSession::send(uint8_t opcode, PString& payload) {
  // One write per frame: header and payload travel in the same TLS record.
  uint8_t header[ws::kMaxHeader];
  const size_t used = ws::encode(opcode, reinterpret_cast<uint8_t*>(&payload[0]), payload.size(), link_->random(),
                                 header);
  payload.insert(0, reinterpret_cast<const char*>(header), used);
  return link_->write(reinterpret_cast<const uint8_t*>(payload.data()), payload.size());
}

void LiveSession::goodbye() {
  message_.assign("\x03\xE8", 2);  // 1000: normal closure
  send(ws::kClose, message_);
}

bool LiveSession::sendAnswers() {
  while (outboxFull_.load()) {
    PString next;
    {
      std::lock_guard<std::mutex> guard(lock_);
      if (!outbox_.empty()) {
        next.swap(outbox_.front());
        outbox_.erase(outbox_.begin());
      }
      outboxFull_ = !outbox_.empty();
      if (outbox_.empty()) owing_ = false;
    }
    if (!next.empty() && !send(ws::kText, next)) return false;
  }
  return true;
}

bool LiveSession::sendMic() {
  const bool flush = flushMic_.load();
  const size_t ready = mic_.available();
  if (ready >= kMicChunk || (flush && ready >= 2)) {
    PVector<uint8_t> pcm(ready < kMicChunk ? ready & ~static_cast<size_t>(1) : kMicChunk);
    mic_.read(pcm.data(), pcm.size());
    message_.assign("{\"realtimeInput\":{\"audio\":{\"mimeType\":\"audio/pcm;rate=16000\",\"data\":\"");
    appendBase64(message_, pcm.data(), pcm.size());
    message_ += "\"}}}";
    return send(ws::kText, message_);
  }
  if (flush) {
    flushMic_ = false;
    message_.assign("{\"realtimeInput\":{\"audioStreamEnd\":true}}");
    return send(ws::kText, message_);
  }
  return true;
}

LiveSession::End LiveSession::run(LiveTransport& link, const LiveConfig& config, const std::atomic<bool>& cancel) {
  link_ = &link;
  cancel_ = &cancel;
  frames_.reset();
  json_.reset();
  ready_ = false;
  everReady_ = goAway_ = closed_ = failed_ = false;
  closeCode_ = 0;
  closeReason_.clear();
  incoming_.clear();
  closeTurn();

  PString setup;
  buildSetup(setup, config, handle_);
  if (!send(ws::kText, setup)) return End::kLost;

  PVector<uint8_t> buffer(kReadBlock);
  const uint32_t started = link.now();
  uint32_t heardAt = started;
  uint32_t pingAt = started;
  End end = End::kLost;
  while (true) {
    if (cancel.load()) {
      goodbye();
      end = End::kCancelled;
      break;
    }
    const int n = link.read(buffer.data(), buffer.size(), 10);
    if (n < 0) break;
    if (n > 0) {
      if (!frames_.feed(buffer.data(), static_cast<size_t>(n))) break;
      heardAt = link.now();  // after feed(): it may have waited for the speaker
      if (closed_ || failed_) {
        end = End::kClosed;
        break;
      }
    }
    const uint32_t now = link.now();
    if (!ready_.load()) {
      if (now - started > kSetupTimeoutMs) break;
      continue;
    }
    if (goAway_ && !turnOpen_.load() && !owing_.load()) {
      goodbye();
      end = End::kReconnect;
      break;
    }
    if (!sendAnswers() || !sendMic()) break;
    if (now - heardAt > kLostAfterMs) break;
    if (now - heardAt > kPingAfterMs && now - pingAt > kPingAfterMs) {
      pingAt = now;
      message_.clear();
      if (!send(ws::kPing, message_)) break;
    }
  }
  ready_ = false;
  closeTurn();
  voidCalls();  // the next connection does not know them
  link_ = nullptr;
  return end;
}

void LiveSession::closeTurn() {
  if (!turnOpen_.load()) return;
  turnOpen_ = false;
  ++turnId_;
  ++turns_;
}

void LiveSession::onControl(uint8_t opcode, const uint8_t* payload, size_t length) {
  if (opcode == ws::kPing) {
    message_.assign(reinterpret_cast<const char*>(payload), length);
    send(ws::kPong, message_);
  } else if (opcode == ws::kClose) {
    closed_ = true;
    if (length >= 2) {
      closeCode_ = static_cast<uint16_t>(payload[0] << 8 | payload[1]);
      closeReason_.assign(reinterpret_cast<const char*>(payload) + 2, length - 2);
    }
  }
}

void LiveSession::onObject(const char* path) {
  if (strcmp(path, "setupComplete") == 0) {
    everReady_ = true;
    ready_ = true;
  } else if (strcmp(path, "goAway") == 0) {
    goAway_ = true;
  } else if (strcmp(path, "toolCall.functionCalls") == 0) {
    incoming_.emplace_back();
  } else if (strcmp(path, "toolCall.functionCalls.args") == 0 && !incoming_.empty()) {
    json_.capture(incoming_.back().input, kMaxInput);
  } else if (strcmp(path, "toolCallCancellation") == 0) {
    voidCalls();
  }
}

void LiveSession::onMessageEnd() {
  json_.reset();
  if (incoming_.empty()) return;
  if (incoming_.size() > kMaxCalls) incoming_.resize(kMaxCalls);
  {
    std::lock_guard<std::mutex> guard(lock_);
    calls_.swap(incoming_);
    owing_ = true;
    callsWaiting_ = true;
  }
  incoming_.clear();
  closeTurn();  // nothing more is said until the results arrive
}

void LiveSession::onLiteral(const char* path, const char* text) {
  if (strncmp(path, "serverContent.", 14) != 0 || strcmp(text, "true") != 0) return;
  const char* field = path + 14;
  if (strcmp(field, "interrupted") == 0) {
    speech_.cut();
    ++interruptions_;
    closeTurn();
  } else if (strcmp(field, "generationComplete") == 0 || strcmp(field, "turnComplete") == 0) {
    closeTurn();
  }
}

void LiveSession::onString(const char* path, const char* text, size_t length, bool last) {
  if (strcmp(path, "serverContent.modelTurn.parts.inlineData.data") == 0) {
    if (!turnOpen_.load()) {
      sink_.begin();
      turnOpen_ = true;
    }
    if (skipping()) return;
    sink_.feed(text, length, last, [this]() {
      if (cancel_->load() || skipping()) return false;
      link_->sleep(10);
      return true;
    });
  } else if (strcmp(path, "serverContent.inputTranscription.text") == 0) {
    std::lock_guard<std::mutex> guard(lock_);
    heard_.append(text, length);
  } else if (strcmp(path, "serverContent.outputTranscription.text") == 0) {
    if (skipping()) return;
    std::lock_guard<std::mutex> guard(lock_);
    said_.append(text, length);
  } else if (strcmp(path, "toolCall.functionCalls.id") == 0) {
    if (!incoming_.empty()) incoming_.back().id.append(text, length);
  } else if (strcmp(path, "toolCall.functionCalls.name") == 0) {
    if (!incoming_.empty()) incoming_.back().name.append(text, length);
  } else if (strcmp(path, "sessionResumptionUpdate.newHandle") == 0) {
    nextHandle_.append(text, length);
    if (last) {
      if (!nextHandle_.empty()) handle_ = nextHandle_;
      nextHandle_.clear();
    }
  } else if (strcmp(path, "error.message") == 0) {
    closeReason_.append(text, length);
    if (last) failed_ = true;
  }
}

bool LiveSession::refused() const { return (closed_ || failed_) && !contains(closeReason_, "API key"); }

bool LiveSession::modelMissing() const {
  return !everReady_ && (contains(closeReason_, "not found") || contains(closeReason_, "not supported"));
}

void LiveSession::describe(PString& out) const {
  if (contains(closeReason_, "API key") || contains(closeReason_, "API_KEY")) {
    out.assign("Chave do Google inválida. Confira em Configurações → IA.");
  } else if (contains(closeReason_, "quota") || contains(closeReason_, "RESOURCE_EXHAUSTED") ||
             contains(closeReason_, "rate limit")) {
    out.assign("Cota do Gemini esgotada. Tente de novo mais tarde.");
  } else if (contains(closeReason_, "ermission denied")) {
    out.assign("A chave do Google não tem permissão (API do Gemini ativada?)");
  } else if (!closeReason_.empty()) {
    out.assign("O Gemini encerrou: ");
    out += closeReason_;
  } else {
    out.assign("A conexão com o Gemini caiu.");
  }
}

}  // namespace voice
