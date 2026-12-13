#pragma once

#include <Arduino.h>

#include "core/Psram.h"
#include "ui/Gfx.h"

// Lays out and draws chat text with a practical subset of Markdown:
// headings, paragraphs, bullet and numbered lists, quotes, rules, fenced code
// blocks, tables (monospaced), **bold**, `inline code`, [links](…) and math
// between $…$ / \(…\) / $$…$$, whose common LaTeX commands are rendered as
// Unicode (α, ∑, √, x², x₁, ℝ…).  Characters the fonts lack are mapped to a
// close glyph or dropped, never drawn as boxes.
class RichText {
 public:
  enum Style : uint8_t { kPlain, kBold, kCode, kCodeBlock, kHeading, kQuote, kMath, kLink, kMarker };

  void clear();
  // `markdown` false: plain text with line breaks (user messages).
  void layout(Gfx& gfx, const char* text, size_t length, int16_t width, bool markdown = true);
  int16_t height() const { return height_; }
  int16_t width() const { return width_; }
  // Widest line, for shrink-wrapped bubbles.
  int16_t contentWidth() const { return contentWidth_; }
  // Draws with the top-left corner at (x, y), skipping lines outside
  // [clipTop, clipBottom).
  void draw(Gfx& gfx, int16_t x, int16_t y, int16_t clipTop, int16_t clipBottom,
            uint16_t textColor) const;

  // LaTeX math source → Unicode approximation (exposed for tests and the editor).
  static void texToUnicode(const char* source, size_t length, PString& out);

 private:
  enum Kind : uint8_t { kParagraph, kHeadingLine, kListItem, kQuoteLine, kCodeLine, kRule, kTableLine };
  struct Span {
    uint32_t start;
    uint32_t end;
    uint8_t style;
  };
  struct Fragment {
    uint32_t offset;
    uint16_t length;
    int16_t x;  // relative to the line's content origin
    uint8_t style;
  };
  struct Line {
    uint32_t fragment;
    uint16_t count;
    int16_t y;
    int16_t height;
    int16_t indent;
    uint8_t kind;
  };

  void addBlock(Gfx& gfx, Kind kind, int16_t indent, const char* marker);
  void parseInline(Gfx& gfx, const char* source, size_t length, uint8_t base);
  void append(Gfx& gfx, const char* source, size_t length, uint8_t style, bool sanitize = true);
  void appendCodepoint(Gfx& gfx, uint32_t codepoint, uint8_t style);
  void emitLine(Gfx& gfx, Kind kind, int16_t indent, uint32_t start, uint32_t end, size_t& spanIndex);
  void gap(int16_t pixels);

  static Font fontFor(uint8_t style);

  PString text_;
  PVector<Span> spans_;      // spans of the block being built
  PVector<Fragment> fragments_;
  PVector<Line> lines_;
  uint32_t blockStart_{0};
  int16_t y_{0};
  int16_t height_{0};
  int16_t width_{0};
  int16_t contentWidth_{0};
  bool pendingGap_{false};
  Kind lastKind_{kParagraph};
};
