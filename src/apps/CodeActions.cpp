#include "apps/CodeActions.h"

#include "apps/EditorApp.h"
#include "apps/ScriptsApp.h"
#include "core/AppManager.h"
#include "core/Clipboard.h"
#include "services/FileOps.h"
#include "ui/Theme.h"

void CodeActions::toast(const char* text, uint16_t color) {
  services_->apps->toast(text, color, 2600);
}

PString CodeActions::write(const CodeBlock& block, const char* directory, const char* name) {
  FileOps* ops = services_->files;
  if (ops == nullptr || !ops->available()) {
    toast("MicroSD indisponível", theme::kError);
    return PString();
  }
  if (!ops->exists(directory) && !ops->makeDirectory(directory)) {
    toast("Não foi possível criar a pasta", theme::kError);
    return PString();
  }
  const PString unique = ops->uniqueName(directory, name);
  const PString path = paths::join(directory, unique.c_str());
  if (!ops->writeText(path.c_str(), block.code.data(), block.code.size())) {
    toast("Falha ao gravar no MicroSD", theme::kError);
    return PString();
  }
  return path;
}

void CodeActions::save(const CodeBlock& block, size_t number, Saved saved) {
  pending_ = block;
  pendingName_ = codeblocks::suggestedName(block, number);
  saved_ = std::move(saved);

  Keyboard::Options options;
  options.prompt = "Nome do arquivo";
  options.initial = String(pendingName_.c_str());
  options.maxBytes = 96;
  options.okLabel = "Próximo";
  keyboard_.open(options, [this](bool accepted, const String& text) {
    if (!accepted) return;
    if (!paths::validName(text.c_str())) {
      toast("Nome inválido", theme::kError);
      return;
    }
    pendingName_.assign(text.c_str());
    picker_.openFolder("Salvar em", codeblocks::folderFor(pending_.lang.c_str()),
                       [this](const PString& directory) {
                         const PString path = write(pending_, directory.c_str(), pendingName_.c_str());
                         if (path.empty()) return;
                         PString message("Salvo em ");
                         message += paths::base(path.c_str());
                         toast(message.c_str(), theme::kGood);
                         if (saved_) saved_(path);
                       });
    services_->apps->push(&picker_);
  });
  services_->apps->push(&keyboard_);
}

bool CodeActions::edit(const CodeBlock& block, size_t number) {
  if (services_->editorApp == nullptr) return false;
  const PString name = codeblocks::suggestedName(block, number);
  const PString path = write(block, codeblocks::folderFor(block.lang.c_str()), name.c_str());
  if (path.empty()) return false;
  services_->editorApp->openFile(path.c_str());
  services_->apps->push(services_->editorApp);
  PString message("Salvo em ");
  message += paths::base(path.c_str());
  toast(message.c_str(), theme::kGood);
  return true;
}

void CodeActions::copy(const CodeBlock& block) {
  if (services_->clipboard == nullptr) return;
  services_->clipboard->text = block.code;
  // The editor pastes whole lines: drop the final newline.
  if (!services_->clipboard->text.empty() && services_->clipboard->text.back() == '\n') {
    services_->clipboard->text.pop_back();
  }
  char message[48];
  snprintf(message, sizeof(message), "Copiado: %u linha%s", static_cast<unsigned>(block.lines),
           block.lines == 1 ? "" : "s");
  toast(message, theme::kGood);
}

bool CodeActions::runnable(const CodeBlock& block, ScriptRunner::Lang& lang) {
  if (ScriptRunner::langForTag(block.lang.c_str(), lang)) return true;
  return !block.filename.empty() && ScriptRunner::langForPath(block.filename.c_str(), lang);
}

bool CodeActions::run(const CodeBlock& block, size_t number) {
  ScriptRunner::Job job;
  if (services_->scriptsApp == nullptr || !runnable(block, job.lang)) {
    toast("Só blocos Python ou JavaScript podem ser executados", theme::kWarning);
    return false;
  }
  if (!block.closed) {
    toast("Bloco incompleto: a resposta terminou no meio do código", theme::kWarning);
    return false;
  }
  if (block.code.size() > ScriptsApp::kMaxSourceBytes) {
    toast("Bloco acima de 256 KB", theme::kWarning);
    return false;
  }
  job.source = block.code;
  job.name = codeblocks::suggestedName(block, number);
  job.fromAi = true;  // the confirmation screen says so; nothing runs before "Executar agora"
  services_->scriptsApp->runJob(std::move(job));
  return true;
}
