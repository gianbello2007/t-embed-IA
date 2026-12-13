#pragma once

#include <ArduinoJson.h>

#include "core/Psram.h"

// ArduinoJson documents allocated in PSRAM (API responses, chat history).
class PsramJsonAllocator : public ArduinoJson::Allocator {
 public:
  void* allocate(size_t size) override { return psramAlloc(size); }
  void deallocate(void* pointer) override { heap_caps_free(pointer); }
  void* reallocate(void* pointer, size_t size) override {
    void* moved = heap_caps_realloc(pointer, size, MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
    return moved != nullptr ? moved : realloc(pointer, size);
  }
  static PsramJsonAllocator* instance() {
    static PsramJsonAllocator allocator;
    return &allocator;
  }
};

// ArduinoJson custom writer that appends to a PString.
struct PStringWriter {
  explicit PStringWriter(PString& target) : out(target) {}
  size_t write(uint8_t c) {
    out.push_back(static_cast<char>(c));
    return 1;
  }
  size_t write(const uint8_t* data, size_t length) {
    out.append(reinterpret_cast<const char*>(data), length);
    return length;
  }
  PString& out;
};
