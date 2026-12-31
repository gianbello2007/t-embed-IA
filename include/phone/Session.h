#pragma once

#include <Arduino.h>
#include <FS.h>

#include "core/Event.h"
#include "core/Psram.h"
#include "phone/Protocol.h"
#include "services/FileOps.h"

namespace phone {

// One connection with the phone: Bluetooth (BleLink) or the local network
// (WifiLink).  Bytes arrive whole and in order, or the connection ends.
class Pipe {
 public:
  virtual ~Pipe() = default;
  virtual bool open() const = 0;
  // What has arrived, without waiting (0: nothing).
  virtual size_t read(uint8_t* out, size_t size) = 0;
  // Waits for room.  False: the connection is gone.
  virtual bool write(const uint8_t* data, size_t size) = 0;
  virtual void close() = 0;
  // File bytes per frame that travel best, and how many the phone may send
  // before the board confirms some.
  virtual size_t chunk() const = 0;
  virtual uint32_t window() const = 0;
};

struct WifiOffer {
  uint8_t ip[4];
  uint16_t port;
  uint8_t key[32];
};

// What a session needs from the rest of the firmware; called from the phone
// task (PhoneService, which also is what the simulator runs).
class Board {
 public:
  virtual ~Board() = default;
  virtual void greeted(const char* phoneName) = 0;
  virtual void status(Status& out) = 0;
  virtual void press(InputEventType type) = 0;
  // Text for the keyboard on the screen; false when there is none.
  virtual bool type(const char* text, size_t length, bool done) = 0;
  virtual void setClock(uint32_t unixTime) = 0;
  virtual bool offerWifi(WifiOffer& offer, const char*& why) = 0;
  // The screen is being watched (or no longer).  False: no memory.
  virtual bool watch(bool on) = 0;
  // A frame newer than the last one taken, or nullptr.  It stays as it is
  // until frameDone().
  virtual const uint16_t* takeFrame() = 0;
  virtual void frameDone() = 0;
  // Why the file must not be changed now (open in the editor), or nullptr.
  virtual const char* inUse(const char* path) = 0;
  virtual void filesChanged() = 0;
  // For the screen of the board: what is moving, 0..size.
  virtual void moving(const char* name, bool toPhone, uint32_t done, uint32_t size) = 0;
};

// A file on its way from the phone.  It outlives the session, so an upload
// cut by a dropped connection goes on from where it was on the next one.
struct Upload {
  static constexpr uint32_t kKeepMs = 3 * 60 * 1000;
  static constexpr size_t kBuffer = 16384;

  uint32_t token{0};  // chosen by the phone; 0: none
  const void* owner{nullptr};
  uint32_t size{0};
  uint32_t received{0};
  uint32_t crc{0};
  uint32_t touched{0};
  PutMode mode{PutMode::kNew};
  PString target;
  fs::File file;
  uint8_t* buffer{nullptr};
  size_t buffered{0};
  bool failed{false};
};

// Answers one phone.  Runs in the phone task; files are locked by FileOps
// and the SPI bus, everything else goes through Board.
class Session {
 public:
  Session(Pipe& pipe, Board& board, FileOps& files, Upload& upload);
  ~Session();
  Session(const Session&) = delete;
  Session& operator=(const Session&) = delete;

  bool begin();  // buffers; false without memory
  // Reads and answers, and moves files and frames a piece at a time.  True
  // when there is more to do right away.
  bool work();
  bool alive() const { return alive_ && pipe_.open(); }
  bool transferring() const { return get_.active || deleting_ || upload_.owner == this; }
  uint32_t lastHeard() const { return heard_; }

  // "/a/b" with every part valid for the card.
  static bool validPath(const char* path);

 private:
  static constexpr int32_t kWidth = 320;
  static constexpr int32_t kHeight = 170;
  static constexpr uint8_t kFramesAhead = 2;  // sent and not yet drawn by the phone

  struct Get {
    bool active{false};
    uint8_t id{0};
    fs::File file;
    PString name;
    uint32_t size{0};
    uint32_t at{0};
    uint32_t crc{0};
  };

  void receive(const uint8_t* data, size_t size);
  void handle(Type type, uint8_t id, const uint8_t* payload, size_t length);
  bool send(Writer& w);
  void ok(uint8_t id);
  void error(uint8_t id, Error code, const char* why);
  bool readPath(Reader& r, size_t length, char* out, uint8_t id);
  // False (and answered) when the file may not be changed.
  bool changeable(const char* path, uint8_t id);

  void list(uint8_t id, const char* path);
  void makeFolder(uint8_t id, const char* path);
  void rename(uint8_t id, const char* from, const char* to);
  void remove(uint8_t id, const char* path);
  void startGet(uint8_t id, uint32_t offset, const char* path);
  void sendGet();
  void endGet();
  void startPut(uint8_t id, uint32_t token, uint32_t size, uint8_t mode, const char* path);
  void putData(const uint8_t* data, size_t length);
  bool flushPut();
  void endPut(uint8_t id, uint32_t crc);
  void putFailed(uint8_t id, Error code, const char* why);
  void watch(uint8_t id, uint8_t everyMs);
  bool codeFrame();
  void sendFrame();
  void sendStatus(uint8_t id);

  Pipe& pipe_;
  Board& board_;
  FileOps& files_;
  Upload& upload_;
  bool alive_{true};
  bool greeted_{false};
  uint32_t heard_{0};

  uint8_t* in_{nullptr};   // the frame being received
  size_t inUsed_{0};
  uint8_t* out_{nullptr};  // the frame being sent
  uint8_t* chunk_{nullptr};  // what the pipe delivers

  Status told_{};
  uint32_t toldAt_{0};

  Get get_;
  uint8_t* ahead_{nullptr};  // read from the card before it is needed
  size_t aheadAt_{0};
  size_t aheadUsed_{0};

  uint8_t putId_{0};
  uint32_t putAcked_{0};

  FileJob job_;
  bool deleting_{false};
  uint8_t deleteId_{0};

  bool watching_{false};
  uint16_t* shown_{nullptr};  // what the phone shows
  uint8_t* coded_{nullptr};
  size_t codedSize_{0};
  size_t codedAt_{0};
  bool key_{false};
  uint8_t frame_{0};
  uint8_t drawn_{0};
  uint32_t frameAt_{0};
  uint8_t frameEvery_{0};
};

// Throws away what is left of an upload.
void dropUpload(Upload& upload, FileOps& files);

}  // namespace phone
