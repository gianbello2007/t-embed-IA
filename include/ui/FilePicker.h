#pragma once

#include <Arduino.h>

#include <functional>

#include "core/App.h"
#include "core/Psram.h"
#include "ui/ListView.h"

// Browses the MicroSD and returns one file (or, in folder mode, one folder)
// through a callback.
//   rotate: move · press: open folder / choose · user button: up / close
class FilePicker : public App {
 public:
  using Done = std::function<void(const PString& path, uint32_t size)>;
  // Accepts a file name; nullptr accepts everything.
  using Filter = std::function<bool(const char* name)>;

  struct Entry {
    PString name;
    uint32_t size{0};
    bool directory{false};
  };

  using FolderDone = std::function<void(const PString& directory)>;

  void open(const char* title, const char* startDirectory, Filter filter, Done done);
  // Folder mode: lists only folders; the first row chooses the current one.
  void openFolder(const char* title, const char* startDirectory, FolderDone done);

  const char* name() const override { return "Arquivos"; }
  const char* title() const override { return title_; }
  Icon icon() const override { return Icon::kFolder; }
  void onEnter() override;
  bool handle(const InputEvent& event) override;
  void draw(Gfx& gfx) override;
  bool animating() const override { return list_.animating(); }

  // Reads a directory (sorted: folders first, then names).  Shared with the
  // file manager.  Holds the SPI lock while reading.
  static bool readDirectory(Services& services, const char* path, const Filter& filter,
                            PVector<Entry>& out, size_t maxEntries = 300);
  static void formatSize(uint32_t bytes, char* out, size_t size);

 private:
  void load(const char* path);
  void goUp();
  uint16_t extraRows() const;

  const char* title_{"Escolher arquivo"};
  PString directory_{"/"};
  PString start_{"/"};
  Filter filter_{};
  Done done_{};
  FolderDone folderDone_{};
  bool folderMode_{false};
  PVector<Entry> entries_;
  ListView list_;
  bool error_{false};
};
