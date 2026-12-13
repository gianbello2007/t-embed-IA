#include "apps/CodeViewer.h"

#include "apps/UsbApp.h"
#include "core/AppManager.h"
#include "terminal/CommandLine.h"
#include "ui/CodeStyle.h"
#include "ui/Theme.h"

namespace {
constexpr int16_t kHeaderHeight = 16;
constexpr int16_t kAreaTop = theme::kContentTop + kHeaderHeight;
}  // namespace

void CodeViewer::open(const CodeBlock& block, size_t number, CodeActions& actions, AskChange ask) {
  block_ = block;
  number_ = number;
  actions_ = &actions;
  ask_ = std::move(ask);
  lang_ = codestyle::langFor(block.lang.c_str());
  laidOut_ = false;
  top_ = 0;
}

const char* CodeViewer::title() const {
  const PString name = codeblocks::suggestedName(block_, number_);
  snprintf(title_, sizeof(title_), "[%u] %s", static_cast<unsigned>(number_), name.c_str());
  return title_;
}

void CodeViewer::onEnter() {
  sheet_.close();
  invalidate();
}

void CodeViewer::onExit() {
  lines_.clear();
  lines_.shrink_to_fit();
  rows_.clear();
  rows_.shrink_to_fit();
  laidOut_ = false;
}

void CodeViewer::layout(Gfx& gfx) {
  lines_.clear();
  rows_.clear();
  PString raw;
  size_t start = 0;
  const PString& code = block_.code;
  while (start < code.size()) {
    size_t end = code.find('\n', start);
    if (end == PString::npos) end = code.size();
    raw.assign(code, start, end - start);
    if (!raw.empty() && raw.back() == '\r') raw.pop_back();
    lines_.emplace_back();
    codestyle::expandTabs(raw, lines_.back());
    start = end + 1;
  }
  if (lines_.empty()) lines_.emplace_back();

  char number[12];
  snprintf(number, sizeof(number), "%u", static_cast<unsigned>(lines_.size()));
  const int16_t gutter = gfx.textWidth(number, Font::kSmall) + 8;
  const int16_t charWidth = max<int16_t>(1, gfx.advance(Font::kMono, 'M'));
  const size_t columns = static_cast<size_t>(max<int16_t>(8, (theme::kWidth - gutter - 10) / charWidth));
  for (size_t i = 0; i < lines_.size(); ++i) {
    const PString& text = lines_[i];
    size_t at = 0;
    do {
      const size_t next = codestyle::advanceColumns(text, at, columns);
      rows_.push_back({static_cast<uint32_t>(i), static_cast<uint32_t>(at), static_cast<uint32_t>(next)});
      at = next;
    } while (at < text.size());
  }
  laidOut_ = true;
}

int16_t CodeViewer::visibleRows(Gfx& gfx) const {
  const int16_t rowHeight = gfx.height(Font::kMono) + 1;
  return max<int16_t>(1, (theme::kHeight - kAreaTop - 2) / rowHeight);
}

void CodeViewer::openActions() {
  sheet_.open(title());
  ScriptRunner::Lang lang;
  if (services_->scriptsApp != nullptr && CodeActions::runnable(block_, lang)) {
    sheet_.add(kRun, Icon::kPlay, "Executar", "revisar antes", theme::kAccent);
  }
  const PString folder = cmdline::pretty(codeblocks::folderFor(block_.lang.c_str()));
  sheet_.add(kEdit, Icon::kEditor, "Abrir no editor", folder.c_str());
  sheet_.add(kSave, Icon::kSd, "Salvar no MicroSD", "escolher nome e pasta");
  sheet_.add(kCopy, Icon::kCode, "Copiar", "para colar no editor");
  if (services_->usbApp != nullptr) sheet_.add(kType, Icon::kKeyboard, "Digitar no computador", "teclado USB");
  if (ask_) sheet_.add(kAsk, Icon::kAi, "Pedir alteração à IA");
  invalidate();
}

bool CodeViewer::handle(const InputEvent& event) {
  const int chosen = sheet_.handle(event);
  if (chosen != Sheet::kIgnored) {
    switch (chosen) {
      case kEdit:
        sheet_.close();
        actions_->edit(block_, number_);
        break;
      case kSave:
        sheet_.close();
        actions_->save(block_, number_);
        break;
      case kCopy:
        sheet_.close();
        actions_->copy(block_);
        break;
      case kRun:
        sheet_.close();
        actions_->run(block_, number_);
        return true;
      case kType: {
        sheet_.close();
        const PString name = block_.filename.empty() ? codeblocks::suggestedName(block_, number_) : block_.filename;
        services_->usbApp->typeText(block_.code.data(), block_.code.size(), name.c_str());
        return true;
      }
      case kAsk: {
        sheet_.close();
        AskChange ask = ask_;
        const size_t number = number_;
        services_->apps->pop();
        if (ask) ask(number);
        return true;
      }
      default:
        break;
    }
    invalidate();
    return true;
  }

  Gfx& gfx = *services_->gfx;
  if (!laidOut_) layout(gfx);
  const size_t visible = static_cast<size_t>(visibleRows(gfx));
  const size_t maxTop = rows_.size() > visible ? rows_.size() - visible : 0;
  switch (event.type) {
    case InputEventType::kRotateClockwise:
    case InputEventType::kRotateCounterClockwise: {
      const uint32_t now = millis();
      const uint32_t gap = now - lastRotate_;
      lastRotate_ = now;
      const size_t step = gap < 35 ? 6 : (gap < 80 ? 3 : 1);
      if (event.type == InputEventType::kRotateClockwise) {
        top_ = std::min(maxTop, top_ + step);
      } else {
        top_ = top_ > step ? top_ - step : 0;
      }
      invalidate();
      return true;
    }
    case InputEventType::kPrimaryClick:
    case InputEventType::kPrimaryLongPress:
      openActions();
      return true;
    default:
      return false;
  }
}

void CodeViewer::draw(Gfx& gfx) {
  if (!laidOut_) layout(gfx);
  TFT_eSprite& c = gfx.canvas();
  c.fillRect(0, theme::kContentTop, theme::kWidth, theme::kContentHeight, theme::kCodeBackground);

  // Header: language, size, hint.
  c.fillRect(0, theme::kContentTop, theme::kWidth, kHeaderHeight, theme::kSurface);
  char info[64];
  snprintf(info, sizeof(info), "%s · %u linha%s%s", syntax::label(lang_),
           static_cast<unsigned>(block_.lines), block_.lines == 1 ? "" : "s",
           block_.closed ? "" : " · incompleto");
  gfx.text(info, 6, theme::kContentTop + 2, Font::kSmall, block_.closed ? theme::kTextMuted : theme::kWarning);
  gfx.text("clique: ações", theme::kWidth - 6, theme::kContentTop + 2, Font::kSmall, theme::kTextFaint,
           TR_DATUM);

  char number[12];
  snprintf(number, sizeof(number), "%u", static_cast<unsigned>(lines_.size()));
  const int16_t gutter = gfx.textWidth(number, Font::kSmall) + 8;
  const int16_t rowHeight = gfx.height(Font::kMono) + 1;
  const size_t visible = static_cast<size_t>(visibleRows(gfx));
  int16_t y = kAreaTop + 1;
  size_t highlighted = SIZE_MAX;
  for (size_t r = top_; r < rows_.size() && r < top_ + visible; ++r) {
    const Row& row = rows_[r];
    const PString& text = lines_[row.line];
    if (row.start == 0) {
      snprintf(number, sizeof(number), "%u", static_cast<unsigned>(row.line + 1));
      gfx.text(number, gutter - 3, y + 1, Font::kSmall, theme::kTextFaint, TR_DATUM);
    }
    if (highlighted != row.line) {
      spans_.clear();
      syntax::highlight(lang_, text.data(), text.size(), spans_);
      highlighted = row.line;
    }
    int16_t x = gutter + 2;
    for (const syntax::Span& span : spans_) {
      const size_t s = std::max<size_t>(span.start, row.start);
      const size_t e = std::min<size_t>(static_cast<size_t>(span.start) + span.length, row.end);
      if (s >= e) continue;
      gfx.textN(text.data() + s, e - s, x, y, Font::kMono, codestyle::color(span.kind));
      x += gfx.measure(text.data() + s, e - s, Font::kMono);
    }
    y += rowHeight;
  }
  gfx.scrollbar(theme::kWidth - 3, kAreaTop + 1, theme::kHeight - kAreaTop - 2,
                static_cast<int32_t>(rows_.size()), static_cast<int32_t>(visible),
                static_cast<int32_t>(top_));
  sheet_.draw(gfx);
}
