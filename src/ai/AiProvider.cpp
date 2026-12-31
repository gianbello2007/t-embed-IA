#include "ai/AiProvider.h"

namespace {
struct MimeEntry {
  const char* extension;
  const char* mime;
};

const MimeEntry kMimeTypes[] = {
    {"jpg", "image/jpeg"},  {"jpeg", "image/jpeg"}, {"png", "image/png"},
    {"gif", "image/gif"},   {"webp", "image/webp"}, {"pdf", "application/pdf"},
    {"wav", "audio/wav"},   {"mp3", "audio/mpeg"},  {"txt", "text/plain"},
    {"md", "text/plain"},   {"csv", "text/plain"},  {"json", "text/plain"},
    {"c", "text/plain"},    {"cpp", "text/plain"},  {"h", "text/plain"},
    {"hpp", "text/plain"},  {"ino", "text/plain"},  {"py", "text/plain"},
    {"js", "text/plain"},   {"ts", "text/plain"},   {"html", "text/plain"},
    {"css", "text/plain"},  {"xml", "text/plain"},  {"yaml", "text/plain"},
    {"yml", "text/plain"},  {"log", "text/plain"},  {"ini", "text/plain"},
    {"toml", "text/plain"}, {"sh", "text/plain"},   {"tex", "text/plain"},
};
}  // namespace

const char* mimeForPath(const char* path) {
  const char* dot = strrchr(path, '.');
  if (dot == nullptr || dot[1] == '\0') return nullptr;
  for (const MimeEntry& entry : kMimeTypes) {
    if (strcasecmp(dot + 1, entry.extension) == 0) return entry.mime;
  }
  return nullptr;
}

bool containsIgnoreCase(const char* haystack, const char* needle) {
  const size_t length = strlen(needle);
  if (length == 0) return true;
  for (const char* p = haystack; *p != '\0'; ++p) {
    if (strncasecmp(p, needle, length) == 0) return true;
  }
  return false;
}

const char* toolResult(const ToolCall& call) {
  if (!call.done) return "Não foi executada: a conversa foi interrompida antes.";
  return call.result.empty() ? "Feito." : call.result.c_str();
}

const ChatAttachment* toolImage(const ToolCall& call, const AiRequestSettings& settings) {
  return call.done && !call.failed && !settings.compat && !call.image.path.empty() ? &call.image : nullptr;
}

PString callsAsText(const ChatMessage& message) {
  PString out("[Ações no aparelho:");
  for (const ToolCall& call : message.calls) {
    out += "\n- ";
    out += call.label.empty() ? call.name : call.label;
    out += ": ";
    out += toolResult(call);
  }
  out += "]";
  return out;
}

PString hostOf(const char* url) {
  const char* from = strstr(url, "://");
  from = from != nullptr ? from + 3 : url;
  if (strncmp(from, "www.", 4) == 0) from += 4;
  return PString(from, strcspn(from, "/?#: "));
}

void appendSources(AiReply& reply, const PVector<PString>& hosts) {
  PVector<PString> once;
  for (const PString& host : hosts) {
    if (host.empty() || once.size() >= 5) continue;
    bool known = false;
    for (const PString& other : once) known = known || other == host;
    if (!known) once.push_back(host);
  }
  if (once.empty() || reply.text.empty()) return;
  reply.text += "\n\n*Fontes: ";
  for (size_t i = 0; i < once.size(); ++i) {
    if (i > 0) reply.text += ", ";
    reply.text += once[i];
  }
  reply.text += "*";
}
