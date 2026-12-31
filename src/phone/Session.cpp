#include "phone/Session.h"

#include <SD.h>

#include "hardware/SpiBus.h"
#include "core/Version.h"
#include "phone/ScreenCodec.h"
#include "usb/TransferProtocol.h"

namespace phone {
namespace {

constexpr const char* kPart = "/T-EMBED-AI/TEMP/celular.part";
constexpr size_t kReadAhead = 16384;
constexpr size_t kMaxEntries = 2000;
constexpr uint32_t kStatusEveryMs = 5000;  // counters; what matters goes at once
constexpr uint32_t kStatusGapMs = 250;
constexpr uint32_t kSliceMs = 25;

constexpr const char* kNoCardText = "Sem MicroSD na placa.";

class Bus {
 public:
  explicit Bus(SpiBus& bus) : bus_(bus) { bus_.lock(); }
  ~Bus() { bus_.unlock(); }
  Bus(const Bus&) = delete;
  Bus& operator=(const Bus&) = delete;

 private:
  SpiBus& bus_;
};

}  // namespace

Session::Session(Pipe& pipe, Board& board, FileOps& files, Upload& upload)
    : pipe_(pipe), board_(board), files_(files), upload_(upload), heard_(millis()) {}

Session::~Session() {
  endGet();
  if (deleting_) job_.reset();
  if (upload_.owner == this) upload_.owner = nullptr;  // it may go on in the next session
  if (watching_) board_.watch(false);
  heap_caps_free(in_);
  heap_caps_free(out_);
  heap_caps_free(chunk_);
  heap_caps_free(ahead_);
  heap_caps_free(shown_);
  heap_caps_free(coded_);
}

bool Session::begin() {
  in_ = static_cast<uint8_t*>(psramAlloc(kHeader + kMaxPayload));
  out_ = static_cast<uint8_t*>(psramAlloc(kHeader + kMaxPayload));
  chunk_ = static_cast<uint8_t*>(psramAlloc(kMaxPayload));
  job_.begin(files_);
  return in_ != nullptr && out_ != nullptr && chunk_ != nullptr;
}

bool Session::validPath(const char* path) {
  const size_t length = strlen(path);
  if (path[0] != '/' || length > kMaxPath) return false;
  if (length == 1) return true;
  char part[97];
  for (const char* p = path + 1;;) {
    const char* end = strchr(p, '/');
    const size_t n = end != nullptr ? static_cast<size_t>(end - p) : strlen(p);
    if (n == 0 || n >= sizeof(part)) return false;
    memcpy(part, p, n);
    part[n] = '\0';
    if (!paths::validName(part)) return false;
    if (end == nullptr) return true;
    p = end + 1;
  }
}

// -------------------------------------------------------------------- frames

bool Session::work() {
  bool busy = false;
  // A few rounds, so a fast phone does not keep the screen and files waiting.
  for (int i = 0; i < 8 && alive(); ++i) {
    const size_t got = pipe_.read(chunk_, kMaxPayload);
    if (got == 0) break;
    heard_ = millis();
    receive(chunk_, got);
    busy = true;
  }
  if (!alive() || !greeted_) return busy;

  if (codedAt_ < codedSize_ || codeFrame()) {
    sendFrame();
    busy = true;
  }
  if (get_.active) {
    sendGet();
    busy = true;
  }
  if (deleting_) {
    job_.step(kSliceMs);
    if (!job_.active()) {
      deleting_ = false;
      if (job_.phase() == FileJob::Phase::kDone) {
        ok(deleteId_);
      } else {
        error(deleteId_, Error::kStorage, job_.error());
      }
      board_.filesChanged();
    }
    busy = true;
  }
  if (millis() - toldAt_ >= kStatusGapMs) {
    Status now;
    board_.status(now);
    if (now.differs(told_) || millis() - toldAt_ >= kStatusEveryMs) sendStatus(0);
  }
  return busy;
}

void Session::receive(const uint8_t* data, size_t size) {
  while (size > 0 && alive_) {
    const size_t want = inUsed_ < kHeader ? kHeader : kHeader + (in_[2] | in_[3] << 8);
    const size_t take = min(size, want - inUsed_);
    memcpy(in_ + inUsed_, data, take);
    inUsed_ += take;
    data += take;
    size -= take;
    if (inUsed_ < kHeader) return;
    const size_t length = in_[2] | in_[3] << 8;
    if (length > kMaxPayload) {  // out of step: nothing after this can be trusted
      alive_ = false;
      return;
    }
    if (inUsed_ < kHeader + length) continue;
    inUsed_ = 0;
    handle(static_cast<Type>(in_[0]), in_[1], in_ + kHeader, length);
  }
}

bool Session::send(Writer& w) {
  const size_t size = w.finish();
  if (alive_ && !pipe_.write(out_, size)) alive_ = false;
  return alive_;
}

void Session::ok(uint8_t id) {
  Writer w(out_, Type::kOk, id);
  send(w);
}

void Session::error(uint8_t id, Error code, const char* why) {
  Writer w(out_, Type::kError, id);
  w.u8(static_cast<uint8_t>(code)).text(why);
  send(w);
}

bool Session::readPath(Reader& r, size_t length, char* out, uint8_t id) {
  if (r.text(length, out, kMaxPath + 1) && validPath(out)) return true;
  error(id, Error::kBadRequest, "Nome inválido para o MicroSD.");
  return false;
}

void Session::handle(Type type, uint8_t id, const uint8_t* payload, size_t length) {
  Reader r(payload, length);
  char path[kMaxPath + 1];
  if (type == Type::kHello) {
    char name[64];
    r.u8();  // the phone decides whether it can talk to this version
    const uint8_t n = r.u8();
    r.text(n, name, sizeof(name));
    greeted_ = true;
    board_.greeted(name);
    Writer w(out_, Type::kInfo, id);
    w.u8(kVersion).u16(kWidth).u16(kHeight).str8(T_EMBED_AI_VERSION).str8("T-Embed");
    send(w);
    sendStatus(0);
    return;
  }
  if (!greeted_) return;

  switch (type) {
    case Type::kPing: {
      Writer w(out_, Type::kPong, id);
      w.bytes(payload, length);
      send(w);
      return;
    }
    case Type::kStatus:
      sendStatus(id);
      return;
    case Type::kInput: {
      const uint8_t event = r.u8();
      const uint8_t times = r.u8();
      if (!r.ok() || event > static_cast<uint8_t>(InputEventType::kBackLongPress)) return;
      for (uint8_t i = 0; i < min<uint8_t>(times, 24); ++i) board_.press(static_cast<InputEventType>(event));
      return;
    }
    case Type::kText: {
      const uint8_t flags = r.u8();
      if (!r.ok() || memchr(r.here(), 0, r.left()) != nullptr) {
        error(id, Error::kBadRequest, "Texto inválido.");
      } else if (board_.type(reinterpret_cast<const char*>(r.here()), r.left(), (flags & kTextDone) != 0)) {
        ok(id);
      } else {
        error(id, Error::kNoKeyboard, "Abra um campo de texto no T-Embed.");
      }
      return;
    }
    case Type::kClock:
      board_.setClock(r.u32());
      ok(id);
      return;
    case Type::kWifi: {
      WifiOffer offer;
      const char* why = "";
      if (!board_.offerWifi(offer, why)) {
        error(id, Error::kNoWifi, why);
        return;
      }
      Writer w(out_, Type::kWifiIs, id);
      w.bytes(offer.ip, 4).u16(offer.port).bytes(offer.key, sizeof(offer.key));
      send(w);
      memset(offer.key, 0, sizeof(offer.key));
      memset(out_, 0, kHeader + 64);
      return;
    }
    case Type::kScreen:
      watch(id, r.u8());
      return;
    case Type::kScreenAck:
      drawn_ = r.u8();
      return;
    case Type::kCancel:
      endGet();
      if (upload_.owner == this) dropUpload(upload_, files_);
      return;
    case Type::kPutData:
      putData(payload, length);
      return;
    case Type::kPutEnd:
      endPut(id, r.u32());
      return;
    default:
      break;
  }

  // The rest is about files.
  if (!files_.available()) {
    error(id, Error::kNoCard, kNoCardText);
    return;
  }
  switch (type) {
    case Type::kList:
      if (readPath(r, r.left(), path, id)) list(id, path);
      return;
    case Type::kMakeFolder:
      if (readPath(r, r.left(), path, id)) makeFolder(id, path);
      return;
    case Type::kRename: {
      char to[kMaxPath + 1];
      if (!readPath(r, r.u16(), path, id)) return;
      if (readPath(r, r.u16(), to, id)) rename(id, path, to);
      return;
    }
    case Type::kDelete:
      if (readPath(r, r.left(), path, id)) remove(id, path);
      return;
    case Type::kSpace: {
      const uint64_t total = files_.totalBytes();
      const uint64_t left = files_.freeBytes();
      Writer w(out_, Type::kSpaceIs, id);
      w.u64(total).u64(left);
      send(w);
      return;
    }
    case Type::kGet: {
      const uint32_t offset = r.u32();
      if (readPath(r, r.left(), path, id)) startGet(id, offset, path);
      return;
    }
    case Type::kPut: {
      const uint32_t token = r.u32();
      const uint32_t size = r.u32();
      const uint8_t mode = r.u8();
      if (readPath(r, r.left(), path, id)) startPut(id, token, size, mode, path);
      return;
    }
    default:
      error(id, Error::kBadRequest, "Pedido desconhecido: atualize o T-Embed.");
  }
}

void Session::sendStatus(uint8_t id) {
  board_.status(told_);
  toldAt_ = millis();
  Writer w(out_, Type::kStatusIs, id);
  told_.write(w);
  send(w);
}

// --------------------------------------------------------------------- files

bool Session::changeable(const char* path, uint8_t id) {
  if (files_.isProtected(path)) {
    error(id, Error::kDenied, "Esta pasta é do sistema e não pode mudar.");
    return false;
  }
  const char* why = board_.inUse(path);
  if (why != nullptr) {
    error(id, Error::kDenied, why);
    return false;
  }
  return true;
}

void Session::list(uint8_t id, const char* path) {
  PVector<DirEntry> entries;
  if (!files_.list(path, entries, SortMode::kName, kMaxEntries)) {
    error(id, Error::kNotFound, "Pasta não encontrada.");
    return;
  }
  size_t i = 0;
  do {
    Writer w(out_, Type::kEntries, id);
    w.u8(0);
    for (; i < entries.size(); ++i) {
      const DirEntry& e = entries[i];
      if (w.room() < 10 + min<size_t>(e.name.size(), 255)) break;
      w.u8(e.directory ? 1 : 0).u32(e.size).u32(static_cast<uint32_t>(e.modified)).str8(e.name.c_str());
    }
    out_[kHeader] = i >= entries.size() ? 1 : 0;
    if (!send(w)) return;
  } while (i < entries.size());
}

void Session::makeFolder(uint8_t id, const char* path) {
  if (files_.exists(path)) {
    error(id, Error::kExists, "Já existe algo com esse nome.");
  } else if (files_.makeDirectory(path)) {
    ok(id);
    board_.filesChanged();
  } else {
    error(id, Error::kStorage, "Não deu para criar a pasta.");
  }
}

void Session::rename(uint8_t id, const char* from, const char* to) {
  if (!changeable(from, id)) return;
  DirEntry entry;
  if (!files_.stat(from, entry)) {
    error(id, Error::kNotFound, "O arquivo não está mais no cartão.");
  } else if (entry.directory && paths::within(to, from)) {
    error(id, Error::kBadRequest, "Uma pasta não cabe dentro dela mesma.");
  } else if (files_.exists(to)) {
    error(id, Error::kExists, "Já existe algo com esse nome.");
  } else if (files_.rename(from, to)) {
    ok(id);
    board_.filesChanged();
  } else {
    error(id, Error::kStorage, "Não deu para mudar o nome.");
  }
}

void Session::remove(uint8_t id, const char* path) {
  if (!changeable(path, id)) return;
  if (deleting_) {
    error(id, Error::kBusy, "Ainda apagando o anterior.");
  } else if (!files_.exists(path)) {
    error(id, Error::kNotFound, "O arquivo não está mais no cartão.");
  } else if (!job_.startDelete(path)) {
    error(id, Error::kStorage, job_.error());
  } else {
    deleting_ = true;
    deleteId_ = id;
  }
}

// ----------------------------------------------------------- board to phone

void Session::startGet(uint8_t id, uint32_t offset, const char* path) {
  if (get_.active) {
    error(id, Error::kBusy, "Já há um arquivo a caminho.");
    return;
  }
  if (ahead_ == nullptr) ahead_ = static_cast<uint8_t*>(psramAlloc(kReadAhead));
  if (ahead_ == nullptr) {
    error(id, Error::kStorage, "Sem memória na placa.");
    return;
  }
  uint32_t modified = 0;
  bool found = false;
  {
    Bus bus(files_.bus());
    get_.file = SD.open(path);
    found = get_.file && !get_.file.isDirectory();
    if (found) {
      get_.size = static_cast<uint32_t>(get_.file.size());
      modified = static_cast<uint32_t>(get_.file.getLastWrite());
      found = offset <= get_.size && (offset == 0 || get_.file.seek(offset));
    }
    if (!found && get_.file) get_.file.close();
  }
  if (!found) {
    error(id, Error::kNotFound, "O arquivo não está mais no cartão.");
    return;
  }
  get_.active = true;
  get_.id = id;
  get_.name = paths::base(path);
  get_.at = offset;
  get_.crc = 0;
  aheadAt_ = aheadUsed_ = 0;
  Writer w(out_, Type::kGetStart, id);
  w.u32(get_.size).u32(modified);
  send(w);
}

void Session::sendGet() {
  if (get_.at < get_.size) {
    if (aheadAt_ == aheadUsed_) {
      Bus bus(files_.bus());
      aheadUsed_ = get_.file.read(ahead_, min<size_t>(kReadAhead, get_.size - get_.at));
      aheadAt_ = 0;
    }
    if (aheadUsed_ == 0 || aheadUsed_ > kReadAhead) {
      const uint8_t id = get_.id;
      endGet();
      error(id, Error::kStorage, "Não deu para ler o cartão.");
      return;
    }
    const size_t n = min(aheadUsed_ - aheadAt_, pipe_.chunk());
    Writer w(out_, Type::kGetData, get_.id);
    w.bytes(ahead_ + aheadAt_, n);
    get_.crc = xfer::crc32(ahead_ + aheadAt_, n, get_.crc);
    aheadAt_ += n;
    get_.at += n;
    if (!send(w)) return;
    board_.moving(get_.name.c_str(), true, get_.at, get_.size);
    if (get_.at < get_.size) return;
  }
  Writer w(out_, Type::kGetEnd, get_.id);
  w.u32(get_.crc);
  endGet();
  send(w);
}

void Session::endGet() {
  if (!get_.active) return;
  get_.active = false;
  {
    Bus bus(files_.bus());
    get_.file.close();
  }
  board_.moving("", true, 0, 0);
}

// ----------------------------------------------------------- phone to board

void dropUpload(Upload& upload, FileOps& files) {
  if (upload.token == 0) return;
  {
    Bus bus(files.bus());
    if (upload.file) upload.file.close();
    SD.remove(kPart);
  }
  heap_caps_free(upload.buffer);
  upload = Upload();
}

void Session::startPut(uint8_t id, uint32_t token, uint32_t size, uint8_t mode, const char* path) {
  if (token == 0 || mode > static_cast<uint8_t>(PutMode::kKeepBoth) || strcmp(path, "/") == 0) {
    error(id, Error::kBadRequest, "Pedido de envio inválido.");
    return;
  }
  if (upload_.token != 0 && upload_.owner != nullptr && upload_.owner != this) {
    error(id, Error::kBusy, "Já há um arquivo chegando.");
    return;
  }
  const bool resume = upload_.token == token && upload_.size == size && !upload_.failed && upload_.target == path;
  if (!resume) {
    dropUpload(upload_, files_);
    DirEntry existing;
    const bool exists = files_.stat(path, existing);
    if (exists && (existing.directory || mode == static_cast<uint8_t>(PutMode::kNew))) {
      error(id, Error::kExists, existing.directory ? "Já existe uma pasta com esse nome." : "Já existe um arquivo com esse nome.");
      return;
    }
    if (exists && mode == static_cast<uint8_t>(PutMode::kReplace) && !changeable(path, id)) return;
    DirEntry folder;
    if (!files_.stat(paths::parent(path).c_str(), folder) || !folder.directory) {
      error(id, Error::kNotFound, "A pasta não está mais no cartão.");
      return;
    }
    upload_.buffer = static_cast<uint8_t*>(psramAlloc(Upload::kBuffer));
    bool ready = upload_.buffer != nullptr;
    if (ready) {
      files_.makeDirectory(FileOps::kTempDirectory);  // someone may have deleted it
      Bus bus(files_.bus());
      upload_.file = SD.open(kPart, FILE_WRITE);
      ready = static_cast<bool>(upload_.file);
    }
    if (!ready) {
      heap_caps_free(upload_.buffer);
      upload_ = Upload();
      error(id, Error::kStorage, "Não deu para gravar no cartão.");
      return;
    }
    upload_.token = token;
    upload_.size = size;
    upload_.mode = static_cast<PutMode>(mode);
    upload_.target = path;
  }
  upload_.owner = this;
  upload_.touched = millis();
  putId_ = id;
  putAcked_ = upload_.received;
  Writer w(out_, Type::kPutReady, id);
  w.u32(upload_.received).u32(pipe_.window());
  send(w);
}

bool Session::flushPut() {
  if (upload_.buffered == 0) return true;
  Bus bus(files_.bus());
  const bool good = upload_.file.write(upload_.buffer, upload_.buffered) == upload_.buffered;
  upload_.buffered = 0;
  return good;
}

void Session::putFailed(uint8_t id, Error code, const char* why) {
  dropUpload(upload_, files_);
  board_.moving("", false, 0, 0);
  error(id, code, why);
}

void Session::putData(const uint8_t* data, size_t length) {
  if (upload_.owner != this) return;  // cancelled or failed: the rest is on its way
  if (length > upload_.size - upload_.received) {
    putFailed(putId_, Error::kDamaged, "Chegou mais do que o tamanho do arquivo.");
    return;
  }
  upload_.crc = xfer::crc32(data, length, upload_.crc);
  upload_.touched = millis();
  while (length > 0) {
    const size_t n = min(length, Upload::kBuffer - upload_.buffered);
    memcpy(upload_.buffer + upload_.buffered, data, n);
    upload_.buffered += n;
    upload_.received += n;
    data += n;
    length -= n;
    if (upload_.buffered == Upload::kBuffer && !flushPut()) {
      putFailed(putId_, Error::kStorage, "Não deu para gravar: o cartão está cheio?");
      return;
    }
  }
  if (upload_.received - putAcked_ >= pipe_.window() / 4 || upload_.received == upload_.size) {
    putAcked_ = upload_.received;
    Writer w(out_, Type::kPutAck, putId_);
    w.u32(upload_.received);
    send(w);
    board_.moving(paths::base(upload_.target.c_str()), false, upload_.received, upload_.size);
  }
}

void Session::endPut(uint8_t id, uint32_t crc) {
  if (upload_.owner != this) {
    error(id, Error::kBadRequest, "O envio foi cancelado.");
    return;
  }
  if (upload_.received != upload_.size || upload_.crc != crc) {
    putFailed(id, Error::kDamaged, "O arquivo chegou com erro. Envie de novo.");
    return;
  }
  bool good = flushPut();
  {
    Bus bus(files_.bus());
    upload_.file.close();
  }
  DirEntry written;
  good = good && files_.stat(kPart, written) && written.size == upload_.size;
  if (!good) {
    putFailed(id, Error::kStorage, "Não deu para gravar: o cartão está cheio?");
    return;
  }
  // The editor may have opened it, or another file taken the name, meanwhile.
  PString target = upload_.target;
  if (upload_.mode == PutMode::kKeepBoth) {
    target = files_.uniqueName(paths::parent(target.c_str()).c_str(), paths::base(target.c_str()));
  }
  const bool exists = files_.exists(target.c_str());
  if (exists && upload_.mode == PutMode::kNew) {
    putFailed(id, Error::kExists, "Já existe um arquivo com esse nome.");
    return;
  }
  const char* busy = exists ? board_.inUse(target.c_str()) : nullptr;
  if (busy != nullptr) {
    putFailed(id, Error::kDenied, busy);
    return;
  }
  good = exists ? files_.commitReplace(kPart, target.c_str()) : files_.rename(kPart, target.c_str());
  if (!good) {
    putFailed(id, Error::kStorage, "Não deu para gravar no cartão.");
    return;
  }
  dropUpload(upload_, files_);
  board_.moving("", false, 0, 0);
  board_.filesChanged();
  Writer w(out_, Type::kPutDone, id);
  w.text(target.c_str());
  send(w);
}

// -------------------------------------------------------------------- screen

void Session::watch(uint8_t id, uint8_t everyMs) {
  const bool on = everyMs > 0;
  if (on && shown_ == nullptr) {
    shown_ = static_cast<uint16_t*>(psramAlloc(kWidth * kHeight * 2));
    coded_ = static_cast<uint8_t*>(psramAlloc(screencodec::bound(kWidth * kHeight)));
  }
  if (watching_) board_.watch(false);
  watching_ = false;
  if (on && (shown_ == nullptr || coded_ == nullptr || !board_.watch(true))) {
    error(id, Error::kStorage, "Sem memória na placa para mostrar a tela.");
    return;
  }
  watching_ = on;
  frameEvery_ = everyMs;
  frameAt_ = millis() - everyMs;
  // A new viewer starts from a black screen, whatever was on its way.
  key_ = true;
  codedAt_ = codedSize_ = 0;
  frame_ = drawn_ = 0;
  ok(id);
}

bool Session::codeFrame() {
  if (!watching_ || static_cast<uint8_t>(frame_ - drawn_) >= kFramesAhead) return false;
  if (millis() - frameAt_ < frameEvery_) return false;
  const uint16_t* now = board_.takeFrame();
  if (now == nullptr) return false;
  frameAt_ = millis();
  codedSize_ = screencodec::encode(key_ ? nullptr : shown_, now, kWidth, kHeight, coded_);
  codedAt_ = 0;
  if (codedSize_ > 0) memcpy(shown_, now, kWidth * kHeight * 2);
  board_.frameDone();
  if (codedSize_ > 0) ++frame_;
  return codedSize_ > 0;
}

void Session::sendFrame() {
  const size_t n = min(codedSize_ - codedAt_, pipe_.chunk());
  Writer w(out_, Type::kFrame, 0);
  w.u8(frame_).u8((key_ ? kFrameKey : 0) | (codedAt_ + n == codedSize_ ? kFrameLast : 0)).bytes(coded_ + codedAt_, n);
  codedAt_ += n;
  if (codedAt_ == codedSize_) key_ = false;
  send(w);
}

}  // namespace phone
