#include "ai/CodeBlocks.h"

#include <ctype.h>
#include <string.h>
#include <strings.h>

namespace {

struct Alias {
  const char* tag;
  const char* name;
};

constexpr Alias kAliases[] = {
    {"py", "python"},         {"python", "python"},     {"python3", "python"},
    {"micropython", "python"}, {"js", "javascript"},    {"javascript", "javascript"},
    {"node", "javascript"},   {"mjs", "javascript"},    {"cjs", "javascript"},
    {"jsx", "javascript"},    {"ts", "typescript"},     {"typescript", "typescript"},
    {"tsx", "typescript"},    {"c", "c"},               {"h", "c"},
    {"cpp", "cpp"},           {"c++", "cpp"},           {"cc", "cpp"},
    {"cxx", "cpp"},           {"hpp", "cpp"},           {"ino", "arduino"},
    {"arduino", "arduino"},   {"json", "json"},         {"html", "html"},
    {"htm", "html"},          {"css", "css"},           {"md", "markdown"},
    {"markdown", "markdown"}, {"sh", "bash"},           {"bash", "bash"},
    {"shell", "bash"},        {"zsh", "bash"},          {"console", "bash"},
    {"yaml", "yaml"},         {"yml", "yaml"},          {"xml", "xml"},
    {"svg", "xml"},           {"sql", "sql"},           {"ini", "ini"},
    {"cfg", "ini"},           {"conf", "ini"},          {"toml", "toml"},
    {"java", "java"},         {"go", "go"},             {"rs", "rust"},
    {"rust", "rust"},         {"rb", "ruby"},           {"ruby", "ruby"},
    {"php", "php"},           {"txt", "text"},          {"text", "text"},
    {"plain", "text"},        {"plaintext", "text"},    {"csv", "csv"},
};

struct Extension {
  const char* name;
  const char* ext;
};

constexpr Extension kExtensions[] = {
    {"python", "py"},  {"javascript", "js"}, {"typescript", "ts"}, {"c", "c"},
    {"cpp", "cpp"},    {"arduino", "ino"},   {"json", "json"},     {"html", "html"},
    {"css", "css"},    {"markdown", "md"},   {"bash", "sh"},       {"yaml", "yml"},
    {"xml", "xml"},    {"sql", "sql"},       {"ini", "ini"},       {"toml", "toml"},
    {"java", "java"},  {"go", "go"},         {"rust", "rs"},       {"ruby", "rb"},
    {"php", "php"},    {"csv", "csv"},       {"text", "txt"},
};

bool equalsFolded(const char* a, const char* b) {
  while (*a != '\0' && *b != '\0') {
    if (tolower(static_cast<unsigned char>(*a)) != tolower(static_cast<unsigned char>(*b))) return false;
    ++a;
    ++b;
  }
  return *a == *b;
}

void lower(PString& text) {
  for (char& c : text) c = static_cast<char>(tolower(static_cast<unsigned char>(c)));
}

// A plain file name: 1..64 bytes, a dot followed by an extension, no path
// separators, wildcards, quotes or control characters, not hidden.
bool safeFileName(const PString& name) {
  if (name.empty() || name.size() > 64 || name[0] == '.' || name[0] == ' ') return false;
  const size_t dot = name.rfind('.');
  if (dot == PString::npos || dot == 0 || dot + 1 >= name.size()) return false;
  for (char c : name) {
    const unsigned char u = static_cast<unsigned char>(c);
    if (u < 0x20 || strchr("/\\:*?\"<>|`", c) != nullptr) return false;
  }
  const char last = name.back();
  return last != ' ' && last != '.';
}

// Strips surrounding quotes and any directory part ("src/main.py" → "main.py").
PString cleanName(const char* begin, const char* end) {
  while (begin < end && (*begin == '"' || *begin == '\'')) ++begin;
  while (end > begin && (end[-1] == '"' || end[-1] == '\'')) --end;
  const char* base = begin;
  for (const char* p = begin; p < end; ++p) {
    if (*p == '/' || *p == '\\') base = p + 1;
  }
  return PString(base, static_cast<size_t>(end - base));
}

const char* extensionOf(const PString& name) {
  const size_t dot = name.rfind('.');
  return dot == PString::npos ? "" : name.c_str() + dot + 1;
}

bool knownExtension(const PString& name) {
  const char* ext = extensionOf(name);
  for (const Alias& alias : kAliases) {
    if (equalsFolded(alias.tag, ext)) return true;
  }
  return false;
}

// Parses the info string of an opening fence.
void parseInfo(const char* info, size_t length, CodeBlock& block) {
  PVector<PString> tokens;
  size_t i = 0;
  while (i < length) {
    while (i < length && (info[i] == ' ' || info[i] == '\t')) ++i;
    if (i >= length) break;
    const size_t start = i;
    char quote = 0;
    while (i < length) {
      const char c = info[i];
      if (quote != 0) {
        if (c == quote) quote = 0;
      } else if (c == '"' || c == '\'') {
        quote = c;
      } else if (c == ' ' || c == '\t') {
        break;
      }
      ++i;
    }
    tokens.emplace_back(info + start, i - start);
  }
  if (tokens.empty()) return;

  // `keyed`: given as title=/file=…, so any safe name is accepted; a bare
  // token must also end in a known extension ("v1.2" is not a file name).
  auto tryName = [&](const char* begin, const char* end, bool keyed) {
    if (!block.filename.empty()) return;
    PString name = cleanName(begin, end);
    if (safeFileName(name) && (keyed || knownExtension(name))) block.filename = name;
  };

  // First token: language, "lang:file", "{.lang}" or a bare file name.
  PString first = tokens[0];
  while (!first.empty() && (first[0] == '{' || first[0] == '.')) first.erase(0, 1);
  while (!first.empty() && first.back() == '}') first.pop_back();
  const size_t colon = first.find(':');
  if (colon != PString::npos) {
    tryName(first.c_str() + colon + 1, first.c_str() + first.size(), false);
    first.resize(colon);
  }
  if (first.find('.') != PString::npos) {
    tryName(first.c_str(), first.c_str() + first.size(), false);
    if (!block.filename.empty() && block.lang.empty()) {
      block.lang = codeblocks::canonical(extensionOf(block.filename));
    }
  } else {
    lower(first);
    block.lang = first.empty() ? PString() : PString(codeblocks::canonical(first.c_str()));
  }

  for (size_t t = 1; t < tokens.size() && block.filename.empty(); ++t) {
    const PString& token = tokens[t];
    const char* begin = token.c_str();
    const char* end = begin + token.size();
    static const char* const kKeys[] = {"title=", "file=", "filename=", "name=", "path=",
                                        "title:", "file:", "filename:", "name:", "path:"};
    bool keyed = false;
    for (const char* key : kKeys) {
      const size_t keyLength = strlen(key);
      if (token.size() > keyLength && strncasecmp(begin, key, keyLength) == 0) {
        tryName(begin + keyLength, end, true);
        keyed = true;
        break;
      }
    }
    if (!keyed && token.find('.') != PString::npos) tryName(begin, end, false);
  }
  if (block.lang.empty() && !block.filename.empty()) {
    block.lang = codeblocks::canonical(extensionOf(block.filename));
  }
}

struct Fence {
  char marker{0};
  size_t count{0};
  size_t indent{0};
};

// Recognises a fence line: up to three spaces, then three or more ` or ~.
bool readFence(const char* line, size_t length, Fence& fence, size_t& infoStart) {
  size_t i = 0;
  while (i < length && i < 3 && line[i] == ' ') ++i;
  if (i >= length || (line[i] != '`' && line[i] != '~')) return false;
  const char marker = line[i];
  const size_t start = i;
  while (i < length && line[i] == marker) ++i;
  if (i - start < 3) return false;
  fence.marker = marker;
  fence.count = i - start;
  fence.indent = start;
  infoStart = i;
  return true;
}

}  // namespace

namespace codeblocks {

const char* canonical(const char* lang) {
  if (lang == nullptr || *lang == '\0') return "";
  for (const Alias& alias : kAliases) {
    if (equalsFolded(alias.tag, lang)) return alias.name;
  }
  return lang;
}

const char* extensionFor(const char* lang) {
  const char* name = canonical(lang);
  for (const Extension& entry : kExtensions) {
    if (strcmp(entry.name, name) == 0) return entry.ext;
  }
  return "txt";
}

const char* folderFor(const char* lang) {
  const char* name = canonical(lang);
  if (strcmp(name, "python") == 0) return "/T-EMBED-AI/SCRIPTS/PYTHON";
  if (strcmp(name, "javascript") == 0 || strcmp(name, "typescript") == 0) {
    return "/T-EMBED-AI/SCRIPTS/JAVASCRIPT";
  }
  if (strcmp(name, "c") == 0 || strcmp(name, "cpp") == 0 || strcmp(name, "arduino") == 0) {
    return "/T-EMBED-AI/SCRIPTS/CPP";
  }
  if (strcmp(name, "bash") == 0) return "/T-EMBED-AI/SCRIPTS";
  if (*name == '\0' || strcmp(name, "markdown") == 0 || strcmp(name, "text") == 0) {
    return "/T-EMBED-AI/DOCUMENTS";
  }
  return "/T-EMBED-AI/PROJECTS";
}

PString suggestedName(const CodeBlock& block, size_t number) {
  if (!block.filename.empty()) return block.filename;
  char name[48];
  snprintf(name, sizeof(name), "codigo-%u.%s", static_cast<unsigned>(number),
           extensionFor(block.lang.c_str()));
  return PString(name);
}

size_t extract(const char* text, size_t length, PVector<CodeBlock>& out) {
  size_t added = 0;
  bool inside = false;
  Fence open;
  CodeBlock block;
  size_t position = 0;
  while (position < length) {
    size_t end = position;
    while (end < length && text[end] != '\n') ++end;
    const char* line = text + position;
    size_t lineLength = end - position;
    if (lineLength > 0 && line[lineLength - 1] == '\r') --lineLength;

    Fence fence;
    size_t infoStart = 0;
    const bool isFence = readFence(line, lineLength, fence, infoStart);
    if (!inside) {
      bool valid = isFence;
      if (valid && fence.marker == '`') {
        for (size_t i = infoStart; i < lineLength; ++i) {
          if (line[i] == '`') valid = false;  // inline code, not a fence
        }
      }
      if (valid) {
        inside = true;
        open = fence;
        block = CodeBlock();
        parseInfo(line + infoStart, lineLength - infoStart, block);
      }
    } else {
      bool closes = isFence && fence.marker == open.marker && fence.count >= open.count;
      if (closes) {
        for (size_t i = infoStart; i < lineLength; ++i) {
          if (line[i] != ' ' && line[i] != '\t') closes = false;
        }
      }
      if (closes) {
        inside = false;
        if (!block.code.empty()) {
          out.push_back(std::move(block));
          ++added;
        }
      } else {
        size_t skip = 0;
        while (skip < open.indent && skip < lineLength && line[skip] == ' ') ++skip;
        block.code.append(line + skip, lineLength - skip);
        block.code += '\n';
        ++block.lines;
      }
    }
    position = end + 1;
  }
  if (inside && !block.code.empty()) {
    block.closed = false;
    out.push_back(std::move(block));
    ++added;
  }
  return added;
}

}  // namespace codeblocks
