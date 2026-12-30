#pragma once
#include <FS.h>
using File = fs::File;
struct SdStub {
  std::string root;
  std::string host(const char* path) const { return root + (strcmp(path, "/") == 0 ? "" : path); }
  File open(const char* path, const char* mode = FILE_READ) { return File(host(path), path, mode); }
  bool exists(const char* path) { return access(host(path).c_str(), F_OK) == 0; }
  bool mkdir(const char* path) { return ::mkdir(host(path).c_str(), 0755) == 0; }
  bool rmdir(const char* path) { return ::rmdir(host(path).c_str()) == 0; }
  bool remove(const char* path) { return ::unlink(host(path).c_str()) == 0; }
  bool rename(const char* from, const char* to) { return ::rename(host(from).c_str(), host(to).c_str()) == 0; }
  uint64_t totalBytes() { return 31914983424ULL; }
  uint64_t usedBytes() { return 1288490188ULL; }
};
extern SdStub SD;
