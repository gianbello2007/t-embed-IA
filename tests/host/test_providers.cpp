// The requests and answers of the Claude and Gemini APIs, with functions:
// feeds recorded streams to the providers and prints every request body, one
// per line, for test_providers.py to check against the rules of each API.
// Needs the ArduinoJson of the firmware build (tests/host/providers.sh).
#include <SD.h>

#include <cstdio>
#include <cstdlib>

#include "ai/ClaudeProvider.h"
#include "ai/GeminiProvider.h"
#include "hardware/SpiBus.h"

SdStub SD;
SerialStub Serial;
uint32_t millis() { return 0; }
uint32_t micros() { return 0; }
void delay(uint32_t) {}
void SpiBus::begin() {}
bool SpiBus::lock(TickType_t) { return true; }
void SpiBus::unlock() {}
const char* AiConfig::effortValue(uint8_t) { return "medium"; }

#define CHECK(condition)                                                        \
  do {                                                                          \
    if (!(condition)) {                                                         \
      fprintf(stderr, "%s:%d: falhou: %s\n", __FILE__, __LINE__, #condition);   \
      exit(1);                                                                  \
    }                                                                           \
  } while (0)

namespace {
void print(const char* name, const AiProvider& provider, const Conversation& chat, const AiRequestSettings& settings) {
  PString body;
  PStringSink sink(body);
  provider.writeChat(sink, chat, settings);
  CountingSink counter;
  provider.writeChat(counter, chat, settings);
  CHECK(counter.total == body.size());
  printf("%s\t%s\n", name, body.c_str());
}

AiReply stream(AiProvider& provider, const AiRequestSettings& settings, std::initializer_list<const char*> events,
               PString& shown) {
  AiReply reply;
  provider.beginStream(settings);
  for (const char* data : events) {
    CHECK(provider.onEvent(PString(), PString(data), reply,
                           [&](const char* text, size_t length) { shown.append(text, length); }));
  }
  provider.endStream(reply);
  return reply;
}

ChatMessage user(const char* text, const char* context = "") {
  ChatMessage m;
  m.text = text;
  m.context = context;
  return m;
}

ChatMessage answer(const AiReply& reply, const char* provider) {
  ChatMessage m;
  m.role = ChatRole::kAssistant;
  m.provider = provider;
  m.model = reply.model;
  m.text = reply.text;
  m.blocks = reply.blocks;
  m.calls = reply.calls;
  return m;
}

void resolve(ChatMessage& m) {
  for (ToolCall& call : m.calls) {
    call.done = true;
    call.result = "Feito \"assim\".\n";
    call.label = "Rótulo";
  }
  if (m.calls.size() > 1) m.calls[1].failed = true;
}

void variants(const char* name, const AiProvider& provider, const Conversation& chat, AiRequestSettings settings) {
  char title[64];
  const auto show = [&](const char* suffix) {
    snprintf(title, sizeof(title), "%s-%s", name, suffix);
    print(title, provider, chat, settings);
  };
  settings.tools = settings.webSearch = true;
  show("completo");
  settings.webSearch = false;
  show("sem-busca");
  settings.webSearch = true;
  settings.compat = true;
  show("compat");
  settings.compat = settings.tools = settings.webSearch = false;
  show("sem-funcoes");
}
}  // namespace

int main(int argc, char** argv) {
  CHECK(argc == 2);  // a folder that stands for the MicroSD
  SD.root = argv[1];
  {
    FILE* file = fopen((SD.root + "/tela.jpg").c_str(), "wb");
    CHECK(file != nullptr && fwrite("\xFF\xD8\xFF\xE0tela", 1, 8, file) == 8);
    fclose(file);
  }
  ClaudeProvider claude;
  GeminiProvider gemini;
  AiRequestSettings forClaude;
  forClaude.provider = AiProviderId::kClaude;
  forClaude.model = "claude-opus-5-5";
  forClaude.system = "Seja breve.";
  forClaude.tools = forClaude.webSearch = true;
  AiRequestSettings forGemini = forClaude;
  forGemini.provider = AiProviderId::kGemini;
  forGemini.model = "gemini-3.6-flash";

  // Claude thinks, writes and asks for two functions; one has no arguments.
  PString shown;
  const AiReply calls = stream(
      claude, forClaude,
      {R"({"type":"message_start","message":{"id":"msg_1","model":"claude-opus-5-5","usage":{"input_tokens":10,"output_tokens":1}}})",
       R"({"type":"content_block_start","index":0,"content_block":{"type":"thinking","thinking":"","signature":""}})",
       R"({"type":"content_block_delta","index":0,"delta":{"type":"signature_delta","signature":"c2ln"}})",
       R"({"type":"content_block_stop","index":0})",
       R"({"type":"content_block_start","index":1,"content_block":{"type":"text","text":""}})",
       R"({"type":"content_block_delta","index":1,"delta":{"type":"text_delta","text":"Vou marcar."}})",
       R"({"type":"content_block_stop","index":1})",
       R"({"type":"content_block_start","index":2,"content_block":{"type":"tool_use","id":"toolu_1","name":"criar_lembrete","input":{}}})",
       R"({"type":"content_block_delta","index":2,"delta":{"type":"input_json_delta","partial_json":""}})",
       R"({"type":"content_block_delta","index":2,"delta":{"type":"input_json_delta","partial_json":"{\"texto\": \"p\u00e3o"}})",
       R"({"type":"content_block_delta","index":2,"delta":{"type":"input_json_delta","partial_json":"\", \"daqui_a_minutos\": 5}"}})",
       R"({"type":"content_block_stop","index":2})",
       R"({"type":"content_block_start","index":3,"content_block":{"type":"tool_use","id":"toolu_2","name":"estado_do_aparelho","input":{}}})",
       R"({"type":"content_block_stop","index":3})",
       R"({"type":"message_delta","delta":{"stop_reason":"tool_use"},"usage":{"output_tokens":50}})",
       R"({"type":"message_stop"})"},
      shown);
  CHECK(shown == "Vou marcar." && calls.text == shown && calls.runCalls && !calls.paused);
  CHECK(calls.calls.size() == 2 && calls.calls[0].name == "criar_lembrete" && calls.calls[0].id == "toolu_1");
  CHECK(calls.calls[0].input == "{\"texto\": \"pão\", \"daqui_a_minutos\": 5}" && calls.calls[1].input.empty());
  CHECK(calls.blocks.find("\"signature\":\"c2ln\"") != PString::npos);

  Conversation chat;
  chat.messages.push_back(user("Me lembre do pão", "<contexto>\nAgora: hoje\n</contexto>"));
  chat.messages.push_back(answer(calls, "claude"));
  resolve(chat.messages.back());
  variants("claude-funcoes", claude, chat, forClaude);
  variants("claude-para-gemini", gemini, chat, forGemini);
  // Interrupted: a call without a result, then a new question.
  chat.messages.back().calls[1].done = false;
  chat.messages.push_back(user("Deixe para lá"));
  variants("claude-interrompido", claude, chat, forClaude);

  // Broken arguments go back as an object.
  Conversation broken;
  broken.messages.push_back(user("x"));
  AiReply bad = stream(
      claude, forClaude,
      {R"({"type":"content_block_start","index":0,"content_block":{"type":"tool_use","id":"toolu_9","name":"leds","input":{}}})",
       R"({"type":"content_block_delta","index":0,"delta":{"type":"input_json_delta","partial_json":"{\"efeito\": \"gi"}})",
       R"({"type":"message_delta","delta":{"stop_reason":"max_tokens"},"usage":{"output_tokens":50}})"},
      shown);
  CHECK(!bad.runCalls && bad.calls.size() == 1);
  broken.messages.push_back(answer(bad, "claude"));
  variants("claude-quebrado", claude, broken, forClaude);

  // A web search that pauses, goes on and quotes its sources.
  shown.clear();
  const AiReply paused = stream(
      claude, forClaude,
      {R"({"type":"content_block_start","index":0,"content_block":{"type":"server_tool_use","id":"srvtoolu_1","name":"web_search"}})",
       R"({"type":"content_block_delta","index":0,"delta":{"type":"input_json_delta","partial_json":"{\"query\":\"placar\"}"}})",
       R"({"type":"content_block_start","index":1,"content_block":{"type":"web_search_tool_result","tool_use_id":"srvtoolu_1","content":[{"type":"web_search_result","url":"https://www.exemplo.com/a","title":"A","encrypted_content":"abc=","page_age":null}]}})",
       R"({"type":"message_delta","delta":{"stop_reason":"pause_turn"},"usage":{"output_tokens":5}})"},
      shown);
  CHECK(paused.paused && !paused.runCalls && paused.text.empty() && paused.calls.empty());
  const AiReply quoted = stream(
      claude, forClaude,
      {R"({"type":"content_block_start","index":0,"content_block":{"type":"text","text":"","citations":[]}})",
       R"({"type":"content_block_delta","index":0,"delta":{"type":"citations_delta","citation":{"type":"web_search_result_location","url":"https://www.exemplo.com/a","title":"A","encrypted_index":"x","cited_text":"2 a 1"}}})",
       R"({"type":"content_block_delta","index":0,"delta":{"type":"text_delta","text":"Foi 2 a 1."}})",
       R"({"type":"message_delta","delta":{"stop_reason":"end_turn"},"usage":{"output_tokens":5}})"},
      shown);
  CHECK(quoted.text == "Foi 2 a 1.\n\n*Fontes: exemplo.com*" && !quoted.paused);
  Conversation search;
  search.messages.push_back(user("Quanto foi o jogo?"));
  search.messages.push_back(answer(paused, "claude"));
  print("claude-pausa", claude, search, forClaude);
  search.messages.push_back(answer(quoted, "claude"));
  search.messages.push_back(user("E ontem?"));
  variants("claude-busca", claude, search, forClaude);

  // Gemini: a signed call and another beside it.
  shown.clear();
  const AiReply parallel = stream(
      gemini, forGemini,
      {R"({"candidates":[{"content":{"role":"model","parts":[{"text":"Pensando","thought":true},{"text":"Já "}]}}]})",
       R"({"candidates":[{"content":{"role":"model","parts":[{"text":"vai."},{"functionCall":{"name":"leds","args":{"efeito":"girar","cor":"#FF0000"},"id":"f1"},"thoughtSignature":"U0lH"},{"functionCall":{"name":"estado_do_aparelho","args":{}}}]}}]})",
       R"({"candidates":[{"content":{"role":"model","parts":[]},"finishReason":"STOP"}],"usageMetadata":{"promptTokenCount":7,"candidatesTokenCount":3},"modelVersion":"gemini-3.6-flash"})"},
      shown);
  CHECK(shown == "Já vai." && parallel.text == shown && parallel.runCalls && parallel.calls.size() == 2);
  CHECK(parallel.calls[0].id == "f1" && parallel.calls[1].id.empty() && parallel.calls[0].name == "leds");
  Conversation other;
  other.messages.push_back(user("Acenda", "<contexto>\n</contexto>"));
  other.messages.push_back(answer(parallel, "gemini"));
  resolve(other.messages.back());
  variants("gemini-funcoes", gemini, other, forGemini);
  variants("gemini-para-claude", claude, other, forClaude);

  // A result with a picture (the computer's screen); a failed one has none.
  for (ToolCall& call : other.messages.back().calls) {
    call.image.path = "/tela.jpg";
    call.image.name = "tela.jpg";
    call.image.mime = "image/jpeg";
    call.image.size = 8;
  }
  variants("gemini-imagem", gemini, other, forGemini);
  variants("imagem-para-claude", claude, other, forClaude);

  // The nested search of Gemini.
  Conversation query;
  query.messages.push_back(user("Dólar hoje"));
  AiRequestSettings nested = forGemini;
  nested.tools = false;
  print("gemini-pesquisa", gemini, query, nested);
  const AiReply found = stream(
      gemini, nested,
      {R"({"candidates":[{"content":{"role":"model","parts":[{"text":"R$ 5"}]},"finishReason":"STOP","groundingMetadata":{"groundingChunks":[{"web":{"uri":"https://vertexaisearch.cloud.google.com/x","title":"bcb.gov.br"}},{"web":{"uri":"https://b","title":"bcb.gov.br"}}]}}]})"},
      shown);
  CHECK(found.text == "R$ 5\n\n*Fontes: bcb.gov.br*" && found.blocks.empty() && !found.runCalls);

  AiReply error;
  CHECK(claude.describeError(400, String(R"({"error":{"type":"invalid_request_error","message":"web search is not enabled"}})"),
                             forClaude, error));
  return 0;
}
