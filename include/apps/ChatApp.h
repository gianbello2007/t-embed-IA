#pragma once

#include "ai/CodeBlocks.h"
#include "ai/Conversation.h"
#include "apps/CodeActions.h"
#include "apps/CodeViewer.h"
#include "apps/VoiceApp.h"
#include "core/App.h"
#include "core/Psram.h"
#include "ui/FilePicker.h"
#include "ui/Keyboard.h"
#include "ui/ListView.h"
#include "ui/RichText.h"
#include "ui/Sheet.h"

class AiConfig;
class AiService;
class Microphone;

// AI chat: conversation list, streamed replies with Markdown, attachments
// from the MicroSD and voice dictation.
//
// The AI may act on the board meanwhile (agent/Toolbox.h): each thing it does
// shows as a line of the conversation, and the answer goes on until it needs
// nothing else.
//
// List:  rotate select · press open · hold delete (press again to confirm)
// Chat:  rotate scroll · press write · hold menu · button back / cancel reply
// The menu lists the code blocks of the conversation (view, save, edit, copy).
class ChatApp : public App {
 public:
  void begin(AiConfig& config, AiService& ai, ConversationStore& store, Microphone& mic);
  // Called every loop, also while another app is on screen, so a reply that
  // keeps streaming in the background is stored as soon as it ends.
  void service();
  // Before pushing: start a new conversation with this file attached and
  // open the keyboard with `suggestion` (editor and file manager).
  void startWithAttachment(const PString& path, uint32_t size, const char* mime,
                           const char* suggestion);

  const char* name() const override { return "Chat"; }
  const char* summary() const override { return "Converse com o Claude ou o Gemini"; }
  const char* title() const override;
  Icon icon() const override { return Icon::kChat; }
  void onEnter() override;
  void onResume() override;
  void onExit() override;
  bool handle(const InputEvent& event) override;
  void tick() override;
  void draw(Gfx& gfx) override;
  bool animating() const override;
  bool keepAwake() const override { return reading_; }

 private:
  enum class Page : uint8_t { kList, kChat };
  enum MenuItem : uint8_t {
    kWrite,
    kCodeBlocks,
    kDictate,
    kReadAloud,
    kAttach,
    kClearAttachments,
    kProvider,
    kModel,
    kNewChat,
    kRename,
    kDeleteChat,
  };

  struct View {
    RichText text;
    int16_t top{0};
    int16_t height{0};
    uint8_t noticeLines{0};
    bool follows{false};  // goes on with the message above: no header
  };

  // List page.
  void showList();
  void refreshList();
  bool handleList(const InputEvent& event);
  void drawList(Gfx& gfx);

  // Chat page.
  void openConversation(const ConversationSummary* summary);
  void newConversation();
  bool handleChat(const InputEvent& event);
  void drawChat(Gfx& gfx);
  void drawMessage(Gfx& gfx, size_t index, int16_t y, int16_t clipTop, int16_t clipBottom);
  void drawAuthor(Gfx& gfx, bool gemini, int16_t y, bool working);
  void drawCalls(Gfx& gfx, const ChatMessage& message, int16_t y, int16_t clipTop, int16_t clipBottom);
  void drawStreaming(Gfx& gfx, int16_t y, int16_t clipTop, int16_t clipBottom);
  void drawEmpty(Gfx& gfx);
  void drawFooter(Gfx& gfx);
  void layoutAll();
  void layoutView(size_t index);
  void relayoutPositions();
  int16_t contentHeight() const;
  int16_t streamingHeight() const;
  void scrollToEnd(bool animate);

  void compose(const PString& initial, bool dictated = false);
  void send(const PString& text);
  void addReply(ChatMessage&& message);
  void addFailure(const PString& error);
  bool request();      // asks the AI for the next part of the answer
  void finishReply();
  // The functions that the last message asks for.
  void startActions();
  void serviceActions();
  void stopActions(const char* why);
  void nextStep();
  void endTurn();
  bool needsContext() const;
  bool follows(size_t index) const;
  // Reads the last reply aloud (Gemini's voice, whoever wrote it).
  int lastReply() const;  // index of the message, -1 when there is none
  void startReading();
  void stopReading();
  void serviceReading();
  void save();

  // Menu.
  void openMenu();
  uint8_t menuCount() const;
  MenuItem menuItem(uint8_t row) const;
  void activateMenu(MenuItem item);
  void drawMenu(Gfx& gfx);
  void attachFile();
  void dictate();
  void renameConversation();
  void collectBlocks();
  void openBlocks();

  AiConfig* config_{nullptr};
  AiService* ai_{nullptr};
  ConversationStore* store_{nullptr};
  Microphone* mic_{nullptr};

  Page page_{Page::kList};
  PVector<ConversationSummary> summaries_;
  ListView list_;
  int16_t confirmDelete_{-1};

  Conversation conversation_;
  PVector<View> views_;
  PVector<ChatAttachment> pending_;
  bool streaming_{false};    // an answer is on its way, whatever it takes
  bool acting_{false};       // running the functions of the last message
  bool waiting_{false};      // the next request waits for another app's
  size_t call_{0};           // of the last message, running now
  uint8_t steps_{0};         // requests made for this answer
  uint32_t turnStartedAt_{0};
  PString streamText_;
  RichText streamView_;
  uint32_t lastStreamLayout_{0};
  bool readNext_{false};     // the question was dictated: read the reply aloud
  bool reading_{false};
  bool fetching_{false};     // the sound is still arriving (the AI task is ours)
  float scroll_{0};
  float scrollTarget_{0};
  bool follow_{true};
  uint32_t lastStep_{0};

  bool menuOpen_{false};
  bool confirmDeleteChat_{false};
  ListView menu_;
  uint32_t menuOpenedAt_{0};

  struct PendingStart {
    bool active{false};
    ChatAttachment attachment;
    PString suggestion;
  } pendingStart_;

  // Code blocks of the open conversation, numbered in order of appearance.
  PVector<CodeBlock> blocks_;
  Sheet blockSheet_;
  CodeActions actions_;
  CodeViewer viewer_;

  Keyboard keyboard_;
  FilePicker picker_;
  VoiceApp voice_;
  Mascot mascot_;
};
