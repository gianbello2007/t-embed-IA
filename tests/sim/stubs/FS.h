// The MicroSD is a folder of the computer (sim::cardRoot).
#pragma once
#include <Arduino.h>
#include <dirent.h>
#include <memory>
#include <sys/stat.h>
#include <unistd.h>
#include <vector>
#define FILE_READ "r"
#define FILE_WRITE "w"
#define FILE_APPEND "a"
enum SeekMode { SeekSet = 0, SeekCur = 1, SeekEnd = 2 };

namespace fs {
class File {
 public:
  File() = default;
  File(const std::string& host, const std::string& path, const char* mode) {
    struct stat info;
    const bool found = ::stat(host.c_str(), &info) == 0;
    if (found && S_ISDIR(info.st_mode)) {
      auto s = std::make_shared<State>();
      s->directory = true;
      s->host = host;
      s->path = path;
      if (DIR* dir = opendir(host.c_str())) {
        while (dirent* entry = readdir(dir)) {
          if (entry->d_name[0] != '.') s->names.push_back(entry->d_name);
        }
        closedir(dir);
      }
      std::sort(s->names.begin(), s->names.end());
      s_ = s;
      return;
    }
    FILE* file = fopen(host.c_str(), mode[0] == 'r' ? "rb" : mode[0] == 'w' ? "wb" : "ab");
    if (file == nullptr) return;
    s_ = std::make_shared<State>();
    s_->file = file;
    s_->host = host;
    s_->path = path;
    s_->modified = found ? info.st_mtime : 0;
  }
  explicit operator bool() const { return s_ != nullptr; }
  bool isDirectory() const { return s_ && s_->directory; }
  const char* path() const { return s_ ? s_->path.c_str() : ""; }
  const char* name() const { return s_ ? s_->path.c_str() + s_->path.rfind('/') + 1 : ""; }
  size_t size() const {
    struct stat info;
    if (!s_ || s_->file == nullptr) return 0;
    fflush(s_->file);
    return fstat(fileno(s_->file), &info) == 0 ? static_cast<size_t>(info.st_size) : 0;
  }
  time_t getLastWrite() const { return s_ ? s_->modified : 0; }
  size_t read(uint8_t* data, size_t n) { return s_ && s_->file ? fread(data, 1, n, s_->file) : 0; }
  int read() { return s_ && s_->file ? fgetc(s_->file) : -1; }
  int available() { return s_ && s_->file ? static_cast<int>(size() - ftell(s_->file)) : 0; }
  size_t readBytes(char* data, size_t n) { return read(reinterpret_cast<uint8_t*>(data), n); }
  size_t readBytesUntil(char end, char* data, size_t n) {
    size_t i = 0;
    for (int c; i < n && (c = read()) >= 0 && c != end;) data[i++] = static_cast<char>(c);
    return i;
  }
  String readStringUntil(char end) {
    String text;
    for (int c; (c = read()) >= 0 && c != end;) text += static_cast<char>(c);
    return text;
  }
  size_t write(const uint8_t* data, size_t n) { return s_ && s_->file ? fwrite(data, 1, n, s_->file) : 0; }
  size_t write(uint8_t c) { return write(&c, 1); }
  size_t print(const char* text) { return write(reinterpret_cast<const uint8_t*>(text), strlen(text)); }
  size_t println(const char* text) { return print(text) + print("\n"); }
  size_t printf(const char* format, ...) __attribute__((format(printf, 2, 3))) {
    char line[512];
    va_list args;
    va_start(args, format);
    vsnprintf(line, sizeof(line), format, args);
    va_end(args);
    return print(line);
  }
  bool seek(uint32_t position, SeekMode mode = SeekSet) {
    return s_ && s_->file && fseek(s_->file, position, mode) == 0;
  }
  size_t position() const { return s_ && s_->file ? ftell(s_->file) : 0; }
  void flush() {}
  void close() { s_.reset(); }
  File openNextFile(const char* mode = FILE_READ) {
    if (!isDirectory() || s_->next >= s_->names.size()) return File();
    const std::string& name = s_->names[s_->next++];
    return File(s_->host + "/" + name, (s_->path == "/" ? "" : s_->path) + "/" + name, mode);
  }

 private:
  struct State {
    ~State() {
      if (file != nullptr) fclose(file);
    }
    FILE* file{nullptr};
    bool directory{false};
    std::string host;
    std::string path;
    std::vector<std::string> names;
    size_t next{0};
    time_t modified{0};
  };
  std::shared_ptr<State> s_;
};
}  // namespace fs
