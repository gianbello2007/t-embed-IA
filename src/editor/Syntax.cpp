#include "editor/Syntax.h"

#include <ctype.h>
#include <string.h>
#include <strings.h>

namespace syntax {
namespace {

constexpr size_t kMaxHighlight = 2048;

const char* const kPythonKeywords[] = {
    "False", "None", "True", "and", "as", "assert", "async", "await", "break", "case",
    "class", "continue", "def", "del", "elif", "else", "except", "finally", "for", "from",
    "global", "if", "import", "in", "is", "lambda", "match", "nonlocal", "not", "or",
    "pass", "raise", "return", "try", "while", "with", "yield", nullptr};
const char* const kPythonTypes[] = {
    "Exception", "abs", "bool", "dict", "enumerate", "filter", "float", "input", "int",
    "isinstance", "len", "list", "map", "max", "min", "object", "open", "print", "range",
    "self", "set", "sorted", "str", "sum", "super", "tuple", "type", "zip", nullptr};
const char* const kJsKeywords[] = {
    "async", "await", "break", "case", "catch", "class", "const", "continue", "debugger",
    "default", "delete", "do", "else", "export", "extends", "false", "finally", "for",
    "function", "get", "if", "import", "in", "instanceof", "let", "new", "null", "of",
    "return", "set", "static", "super", "switch", "this", "throw", "true", "try", "typeof",
    "undefined", "var", "void", "while", "with", "yield", nullptr};
const char* const kJsTypes[] = {
    "Array", "Date", "Error", "JSON", "Map", "Math", "Number", "Object", "Promise", "Set",
    "String", "console", "document", "module", "require", "window", nullptr};
const char* const kCppKeywords[] = {
    "alignas", "auto", "break", "case", "catch", "class", "const", "constexpr", "continue",
    "default", "delete", "do", "else", "enum", "explicit", "extern", "false", "final", "for",
    "friend", "goto", "if", "inline", "mutable", "namespace", "new", "noexcept", "nullptr",
    "operator", "override", "private", "protected", "public", "return", "sizeof", "static",
    "static_cast", "struct", "switch", "template", "this", "throw", "true", "try", "typedef",
    "typename", "union", "using", "virtual", "volatile", "while", nullptr};
const char* const kCppTypes[] = {
    "String", "Serial", "bool", "boolean", "byte", "char", "double", "float", "int",
    "int16_t", "int32_t", "int64_t", "int8_t", "long", "short", "signed", "size_t", "std",
    "uint16_t", "uint32_t", "uint64_t", "uint8_t", "unsigned", "void", nullptr};

class Builder {
 public:
  Builder(PVector<Span>& out, size_t limit) : out_(out), limit_(limit) {}
  void add(size_t start, size_t length, Kind kind) {
    if (length == 0 || start >= limit_) return;
    if (start + length > limit_) length = limit_ - start;
    if (!out_.empty()) {
      Span& last = out_.back();
      if (last.kind == kind && last.start + last.length == start) {
        last.length = static_cast<uint16_t>(last.length + length);
        return;
      }
    }
    out_.push_back(Span{static_cast<uint16_t>(start), static_cast<uint16_t>(length), kind});
  }

 private:
  PVector<Span>& out_;
  size_t limit_;
};

bool inList(const char* const* list, const char* word, size_t length) {
  for (; *list != nullptr; ++list) {
    if (strlen(*list) == length && memcmp(*list, word, length) == 0) return true;
  }
  return false;
}

bool identStart(char c, bool dollar) {
  return isalpha(static_cast<unsigned char>(c)) || c == '_' || (dollar && c == '$') ||
         static_cast<unsigned char>(c) >= 0x80;
}

bool identChar(char c, bool dollar) {
  return identStart(c, dollar) || isdigit(static_cast<unsigned char>(c));
}

size_t skipSpaces(const char* text, size_t length, size_t i) {
  while (i < length && (text[i] == ' ' || text[i] == '\t')) ++i;
  return i;
}

// End (exclusive) of a quoted string starting at `i`.
size_t stringEnd(const char* text, size_t length, size_t i) {
  const char quote = text[i++];
  while (i < length) {
    if (text[i] == '\\') {
      i += 2;
      continue;
    }
    if (text[i++] == quote) break;
  }
  return i > length ? length : i;
}

size_t numberEnd(const char* text, size_t length, size_t i) {
  while (i < length && (isalnum(static_cast<unsigned char>(text[i])) || text[i] == '.' ||
                        text[i] == '_')) {
    ++i;
  }
  return i;
}

void highlightCode(Lang lang, const char* text, size_t length, Builder& b) {
  const bool cStyle = lang == Lang::kJavaScript || lang == Lang::kCpp;
  const bool hashComment = lang == Lang::kPython;
  const bool dollar = lang == Lang::kJavaScript;
  const char* const* keywords = lang == Lang::kPython ? kPythonKeywords
                                : lang == Lang::kCpp  ? kCppKeywords
                                                      : kJsKeywords;
  const char* const* types = lang == Lang::kPython ? kPythonTypes
                             : lang == Lang::kCpp  ? kCppTypes
                                                   : kJsTypes;
  size_t i = skipSpaces(text, length, 0);
  b.add(0, i, Kind::kText);
  if (cStyle && i < length && text[i] == '*') {
    // Continuation of a block comment (common " * text" style).
    b.add(i, length - i, Kind::kComment);
    return;
  }
  if (lang == Lang::kCpp && i < length && text[i] == '#') {
    size_t end = i + 1;
    while (end < length && isalpha(static_cast<unsigned char>(text[end]))) ++end;
    b.add(i, end - i, Kind::kKeyword);
    i = end;
  }
  while (i < length) {
    const char c = text[i];
    if ((hashComment && c == '#') || (cStyle && c == '/' && i + 1 < length && text[i + 1] == '/')) {
      b.add(i, length - i, Kind::kComment);
      return;
    }
    if (cStyle && c == '/' && i + 1 < length && text[i + 1] == '*') {
      const char* close = nullptr;
      for (size_t k = i + 2; k + 1 < length; ++k) {
        if (text[k] == '*' && text[k + 1] == '/') {
          close = text + k;
          break;
        }
      }
      const size_t end = close != nullptr ? static_cast<size_t>(close - text) + 2 : length;
      b.add(i, end - i, Kind::kComment);
      i = end;
      continue;
    }
    if (c == '"' || c == '\'' || (dollar && c == '`') ||
        (lang == Lang::kCpp && c == '<' && i > 0 && strncmp(text, "#include", 8) == 0)) {
      size_t end;
      if (c == '<') {
        const char* close = static_cast<const char*>(memchr(text + i, '>', length - i));
        end = close != nullptr ? static_cast<size_t>(close - text) + 1 : length;
      } else {
        end = stringEnd(text, length, i);
      }
      b.add(i, end - i, Kind::kString);
      i = end;
      continue;
    }
    if (isdigit(static_cast<unsigned char>(c)) ||
        (c == '.' && i + 1 < length && isdigit(static_cast<unsigned char>(text[i + 1])))) {
      const size_t end = numberEnd(text, length, i);
      b.add(i, end - i, Kind::kNumber);
      i = end;
      continue;
    }
    if (lang == Lang::kPython && c == '@' && i + 1 < length && identStart(text[i + 1], false)) {
      size_t end = i + 1;
      while (end < length && (identChar(text[end], false) || text[end] == '.')) ++end;
      b.add(i, end - i, Kind::kType);
      i = end;
      continue;
    }
    if (identStart(c, dollar)) {
      size_t end = i + 1;
      while (end < length && identChar(text[end], dollar)) ++end;
      const char* word = text + i;
      const size_t n = end - i;
      b.add(i, n, inList(keywords, word, n) ? Kind::kKeyword
                  : inList(types, word, n)  ? Kind::kType
                                            : Kind::kText);
      i = end;
      continue;
    }
    b.add(i, 1, strchr("{}[]()<>=+-*/%&|!^~?:;,.", c) != nullptr && c != '\0' ? Kind::kPunct
                                                                                : Kind::kText);
    ++i;
  }
}

void highlightJson(const char* text, size_t length, Builder& b) {
  size_t i = 0;
  while (i < length) {
    const char c = text[i];
    if (c == '"') {
      const size_t end = stringEnd(text, length, i);
      const size_t next = skipSpaces(text, length, end);
      b.add(i, end - i, next < length && text[next] == ':' ? Kind::kTag : Kind::kString);
      i = end;
    } else if (c == '-' || isdigit(static_cast<unsigned char>(c))) {
      const size_t end = numberEnd(text, length, i + 1);
      b.add(i, end - i, Kind::kNumber);
      i = end;
    } else if (isalpha(static_cast<unsigned char>(c))) {
      size_t end = i;
      while (end < length && isalpha(static_cast<unsigned char>(text[end]))) ++end;
      b.add(i, end - i, Kind::kKeyword);
      i = end;
    } else {
      b.add(i, 1, strchr("{}[]:,", c) != nullptr && c != '\0' ? Kind::kPunct : Kind::kText);
      ++i;
    }
  }
}

void highlightMarkdown(const char* text, size_t length, Builder& b) {
  const size_t start = skipSpaces(text, length, 0);
  if (start < length && text[start] == '#') {
    b.add(0, length, Kind::kHeading);
    return;
  }
  if (length - start >= 3 && strncmp(text + start, "```", 3) == 0) {
    b.add(0, length, Kind::kPunct);
    return;
  }
  if (start < length && text[start] == '>') {
    b.add(0, length, Kind::kComment);
    return;
  }
  b.add(0, start, Kind::kText);
  size_t i = start;
  if (i + 1 < length && (text[i] == '-' || text[i] == '*' || text[i] == '+') && text[i + 1] == ' ') {
    b.add(i, 1, Kind::kKeyword);
    ++i;
  } else {
    size_t d = i;
    while (d < length && isdigit(static_cast<unsigned char>(text[d]))) ++d;
    if (d > i && d + 1 < length && text[d] == '.' && text[d + 1] == ' ') {
      b.add(i, d + 1 - i, Kind::kKeyword);
      i = d + 1;
    }
  }
  while (i < length) {
    if (text[i] == '`') {
      const char* close = static_cast<const char*>(memchr(text + i + 1, '`', length - i - 1));
      const size_t end = close != nullptr ? static_cast<size_t>(close - text) + 1 : length;
      b.add(i, end - i, Kind::kString);
      i = end;
    } else if (text[i] == '*' && i + 1 < length && text[i + 1] == '*') {
      const char* close = nullptr;
      for (size_t k = i + 2; k + 1 < length; ++k) {
        if (text[k] == '*' && text[k + 1] == '*') {
          close = text + k;
          break;
        }
      }
      const size_t end = close != nullptr ? static_cast<size_t>(close - text) + 2 : i + 2;
      b.add(i, end - i, close != nullptr ? Kind::kType : Kind::kText);
      i = end;
    } else if (text[i] == ']' && i + 1 < length && text[i + 1] == '(') {
      const char* close = static_cast<const char*>(memchr(text + i, ')', length - i));
      const size_t end = close != nullptr ? static_cast<size_t>(close - text) + 1 : length;
      b.add(i, end - i, Kind::kComment);
      i = end;
    } else {
      b.add(i, 1, Kind::kText);
      ++i;
    }
  }
}

void highlightMarkup(const char* text, size_t length, Builder& b) {
  size_t i = 0;
  while (i < length) {
    if (text[i] == '<' && i + 3 < length && strncmp(text + i, "<!--", 4) == 0) {
      const char* close = nullptr;
      for (size_t k = i + 4; k + 2 < length; ++k) {
        if (strncmp(text + k, "-->", 3) == 0) {
          close = text + k;
          break;
        }
      }
      const size_t end = close != nullptr ? static_cast<size_t>(close - text) + 3 : length;
      b.add(i, end - i, Kind::kComment);
      i = end;
      continue;
    }
    if (text[i] == '<') {
      size_t end = i + 1;
      while (end < length && (text[end] == '/' || text[end] == '?' || text[end] == '!')) ++end;
      while (end < length && (isalnum(static_cast<unsigned char>(text[end])) || text[end] == '-' ||
                              text[end] == ':' || text[end] == '_')) {
        ++end;
      }
      b.add(i, end - i, Kind::kTag);
      i = end;
      // Attributes until '>'.
      while (i < length && text[i] != '>') {
        if (text[i] == '"' || text[i] == '\'') {
          const size_t close = stringEnd(text, length, i);
          b.add(i, close - i, Kind::kString);
          i = close;
        } else if (isalpha(static_cast<unsigned char>(text[i]))) {
          size_t close = i;
          while (close < length && (isalnum(static_cast<unsigned char>(text[close])) ||
                                    text[close] == '-' || text[close] == ':')) {
            ++close;
          }
          b.add(i, close - i, Kind::kType);
          i = close;
        } else {
          b.add(i, 1, Kind::kPunct);
          ++i;
        }
      }
      if (i < length) {
        b.add(i, 1, Kind::kTag);
        ++i;
      }
      continue;
    }
    b.add(i, 1, text[i] == '&' ? Kind::kNumber : Kind::kText);
    ++i;
  }
}

void highlightIni(const char* text, size_t length, Builder& b) {
  const size_t start = skipSpaces(text, length, 0);
  b.add(0, start, Kind::kText);
  if (start >= length) return;
  if (text[start] == '#' || text[start] == ';') {
    b.add(start, length - start, Kind::kComment);
    return;
  }
  if (text[start] == '[') {
    b.add(start, length - start, Kind::kHeading);
    return;
  }
  size_t i = start;
  while (i < length && text[i] != '=' && text[i] != ':') ++i;
  if (i < length) {
    b.add(start, i - start, Kind::kTag);
    b.add(i, 1, Kind::kPunct);
    ++i;
    const size_t value = skipSpaces(text, length, i);
    b.add(i, value - i, Kind::kText);
    if (value < length && (text[value] == '"' || text[value] == '\'')) {
      const size_t end = stringEnd(text, length, value);
      b.add(value, end - value, Kind::kString);
      b.add(end, length - end, Kind::kText);
    } else if (value < length && (isdigit(static_cast<unsigned char>(text[value])) || text[value] == '-')) {
      b.add(value, length - value, Kind::kNumber);
    } else {
      b.add(value, length - value, Kind::kText);
    }
  } else {
    b.add(start, length - start, Kind::kText);
  }
}

}  // namespace

Lang forPath(const char* path) {
  const char* dot = strrchr(path, '.');
  const char* slash = strrchr(path, '/');
  if (dot == nullptr || (slash != nullptr && dot < slash)) return Lang::kPlain;
  const char* ext = dot + 1;
  struct Entry {
    const char* ext;
    Lang lang;
  };
  static const Entry kTable[] = {
      {"py", Lang::kPython},    {"js", Lang::kJavaScript}, {"mjs", Lang::kJavaScript},
      {"ts", Lang::kJavaScript}, {"c", Lang::kCpp},         {"cpp", Lang::kCpp},
      {"cc", Lang::kCpp},       {"h", Lang::kCpp},          {"hpp", Lang::kCpp},
      {"ino", Lang::kCpp},      {"json", Lang::kJson},      {"md", Lang::kMarkdown},
      {"html", Lang::kMarkup},  {"htm", Lang::kMarkup},     {"xml", Lang::kMarkup},
      {"svg", Lang::kMarkup},   {"ini", Lang::kIni},        {"toml", Lang::kIni},
      {"yaml", Lang::kIni},     {"yml", Lang::kIni},        {"cfg", Lang::kIni},
      {"conf", Lang::kIni},
  };
  for (const Entry& entry : kTable) {
    if (strcasecmp(ext, entry.ext) == 0) return entry.lang;
  }
  return Lang::kPlain;
}

const char* label(Lang lang) {
  switch (lang) {
    case Lang::kPython:
      return "PY";
    case Lang::kJavaScript:
      return "JS";
    case Lang::kCpp:
      return "C++";
    case Lang::kJson:
      return "JSON";
    case Lang::kMarkdown:
      return "MD";
    case Lang::kMarkup:
      return "HTML";
    case Lang::kIni:
      return "CFG";
    default:
      return "TXT";
  }
}

void highlight(Lang lang, const char* text, size_t length, PVector<Span>& out) {
  out.clear();
  if (length > 65535) length = 65535;
  const size_t limit = length < kMaxHighlight ? length : kMaxHighlight;
  Builder b(out, limit);
  switch (lang) {
    case Lang::kPython:
    case Lang::kJavaScript:
    case Lang::kCpp:
      highlightCode(lang, text, limit, b);
      break;
    case Lang::kJson:
      highlightJson(text, limit, b);
      break;
    case Lang::kMarkdown:
      highlightMarkdown(text, limit, b);
      break;
    case Lang::kMarkup:
      highlightMarkup(text, limit, b);
      break;
    case Lang::kIni:
      highlightIni(text, limit, b);
      break;
    default:
      b.add(0, limit, Kind::kText);
      break;
  }
  if (limit < length) {
    out.push_back(Span{static_cast<uint16_t>(limit), static_cast<uint16_t>(length - limit), Kind::kText});
  }
}

}  // namespace syntax
