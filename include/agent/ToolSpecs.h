#pragma once

#include <cstddef>
#include <cstdint>

#include "agent/JsonArgs.h"
#include "core/Psram.h"

// The functions of the board that the AI may use, as declared to Claude and
// Gemini.  The list is fixed for a firmware version: both APIs tie parts of
// the history to it, so what is missing at the moment (card, Wi-Fi) is told
// in the result of the call and never by leaving a function out.
// Pure logic, tested on the host; agent/Toolbox.h carries the calls out.
namespace agent {

enum class ToolId : uint8_t {
  kStatus,
  kLeds,
  kSound,
  kAdjust,
  kOpenApp,
  kAddReminder,
  kListReminders,
  kRemoveReminder,
  kListFiles,
  kReadFile,
  kWriteFile,
  kDeleteFile,
  kRunCode,
  kReadNfc,
  kMeasureRadio,
  kScanWifi,
  kPcAct,
  kPcScreen,
  kPcLook,
  kPcWrite,
  kRemember,
  kForget,
  kSearchWeb,
};
constexpr uint8_t kToolCount = static_cast<uint8_t>(ToolId::kSearchWeb) + 1;

struct ToolSpec {
  ToolId id;
  const char* name;
  const char* description;
  const char* properties;  // JSON Schema of the arguments; nullptr: none
  const char* required;    // JSON array of names, or nullptr
};

const ToolSpec& toolSpec(ToolId id);
bool findTool(const char* name, ToolId& id);

// JSON array of tools for the Messages API.  `webSearch` adds Anthropic's
// own search, which replaces kSearchWeb there.
void claudeTools(PString& out, bool webSearch);
// The "tools" array of generateContent; kSearchWeb only with `webSearch`.
void geminiTools(PString& out, bool webSearch);
// The same for the Live API, where Google's own search works beside the
// functions.
void liveTools(PString& out, bool webSearch);

// How the assistant should act; goes after the style instructions.
extern const char kAgentPrompt[];

// What a call does, for the person: "Lembrete: tirar o bolo", "LEDs: girar".
void describeCall(ToolId id, const JsonArgs& args, char* out, size_t size);

}  // namespace agent
