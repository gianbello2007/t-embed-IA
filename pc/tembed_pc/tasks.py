"""Os pedidos da IA que roda na placa (o Chat como agente).

A placa manda um JSON {"tool": nome, "input": argumentos}.  A lista é fechada
como a de `actions.py`, e tudo é conferido aqui antes de acontecer: a IA não
tem como rodar um comando, ler um arquivo do computador nem trocar um que já
existe.  O que mostra algo da pessoa (tela, texto copiado) ou é difícil de
desfazer espera um "Fazer" na tela da placa, e quem decide isso é este
programa, não a IA.
"""

from __future__ import annotations

import json
import os
from dataclasses import dataclass, field
from urllib.parse import urlsplit

from . import actions
from .actions import ActionError, InvalidAction

MAX_REQUEST_BYTES = 128 * 1024
MAX_WRITTEN = 64 * 1024     # letras de um texto para colar ou salvar
MAX_ANSWER_BYTES = 8 * 1024
MAX_WINDOWS = 40
MAX_PLAIN_URL = 100  # letras de um endereço que abre sem perguntar

# O que se abre num editor; nada que o Windows execute com dois cliques.
TEXT_FILES = (".txt", ".md", ".csv", ".json", ".html", ".css", ".xml", ".tex", ".srt", ".ics", ".log", ".yaml", ".yml",
              ".toml", ".sql", ".c", ".h", ".cpp", ".hpp", ".ino", ".java", ".ts", ".rs", ".go")

FIELDS = {"tipo": "type", "alvo": "target", "texto": "text", "navegador": "browser", "enter": "enter",
          "quantidade": "amount"}


@dataclass
class Answer:
    detail: str           # uma linha para a pessoa
    text: str = ""        # para a IA
    image: bytes = b""    # JPEG


@dataclass
class Task:
    label: str                       # uma linha para a pessoa
    run: object                      # (computador, passo(rótulo, i, total)) → Answer
    question: str = ""               # tudo o que vai acontecer; vazio = não pergunta
    steps: list = field(default_factory=list)


def cut(text: str, limit: int = MAX_ANSWER_BYTES) -> str:
    raw = text.encode("utf-8", "replace")
    if len(raw) <= limit:
        return raw.decode("utf-8")
    return raw[:limit].decode("utf-8", "ignore") + "\n[cortado: o texto continua]"


def _text(data: dict, key: str) -> str:
    value = data.get(key, "")
    if not isinstance(value, str):
        raise InvalidAction(f"{key} precisa ser um texto")
    return value


def asks_first(action: actions.Action) -> bool:
    """Além do que sempre pergunta: a IA pode ter lido um arquivo ou uma página
    com ordens escondidas, o que não acontece com um pedido falado."""
    if action.type == "abrir_site":  # um endereço pode levar dados embora
        parts = urlsplit(action.target)
        return bool(parts.query or parts.fragment) or len(action.target) > MAX_PLAIN_URL
    if action.type == "atalho" and action.target == "colar":
        return True  # senão copiar e colar escaparia da pergunta do modo "colar"
    return action.needs_confirmation


def in_full(action: actions.Action) -> str:
    return f"Abrir {action.target}" if action.type == "abrir_site" else action.label


def _act(data: dict) -> Task:
    listed = data.get("acoes")
    if not isinstance(listed, list) or not listed:
        raise InvalidAction("faltou a lista de ações")
    if len(listed) > actions.MAX_ACTIONS:
        raise InvalidAction(f"são no máximo {actions.MAX_ACTIONS} ações por vez")
    built = []
    for item in listed:
        if not isinstance(item, dict) or not set(item) <= set(FIELDS):
            raise InvalidAction("ação com um campo que não existe")
        fields = {FIELDS[key]: value for key, value in item.items() if value is not None}
        for key in ("type", "target", "text", "browser"):
            if not isinstance(fields.get(key, ""), str):
                raise InvalidAction("ação com um campo do tipo errado")
        if not isinstance(fields.get("enter", False), bool) or isinstance(fields.get("amount", 0), bool) \
                or not isinstance(fields.get("amount", 0), (int, float)):
            raise InvalidAction("ação com um campo do tipo errado")
        built.append(actions.build(**{"type": "", **fields}))
    built = actions.tidy(built)

    def run(computer, step):
        computer.start()
        done = []
        for index, action in enumerate(built, 1):
            step(action.label, index, len(built))
            try:
                computer.run(action)
            except ActionError as error:
                if not done:
                    raise
                # A IA precisa saber o que já aconteceu.
                raise ActionError(f"{error} Antes disso, feito: {'; '.join(done)}.") from error
            done.append(action.label)
        return Answer("; ".join(done), "Feito no computador: " + "; ".join(done))

    question = "\n".join(f"{i}. {in_full(action)}" for i, action in enumerate(built, 1))
    return Task("; ".join(action.label for action in built), run,
                question if any(asks_first(action) for action in built) else "")


def _see(data: dict) -> Task:
    def run(computer, step):
        title, image = computer.screenshot()
        return Answer("Imagem da tela enviada", f"Imagem da tela do computador. Janela na frente: {title or '(nenhuma)'}",
                      image)

    return Task("Ver a tela do computador", run,
                "A imagem da tela principal do computador vai para a IA, com tudo o que estiver aparecendo nela.")


def _look(data: dict) -> Task:
    what = _text(data, "o_que")
    if what == "janelas":
        def run(computer, step):
            front, titles = computer.windows()
            lines = [f"Na frente: {front or '(nenhuma)'}", "Abertas:"] + [f"- {title}" for title in titles[:MAX_WINDOWS]]
            return Answer(f"{len(titles)} janelas abertas", cut("\n".join(lines)))
        return Task("Ver as janelas abertas", run)
    if what == "programas":
        def run(computer, step):
            names = sorted(computer.app_names(), key=str.lower)
            return Answer(f"{len(names)} programas", cut("Programas do menu Iniciar:\n" + "\n".join(names)))
        return Task("Ver os programas instalados", run)
    if what == "sistema":
        def run(computer, step):
            return Answer("Estado do computador", cut(computer.system()))
        return Task("Ver o estado do computador", run)
    if what == "texto_copiado":
        def run(computer, step):
            text = computer.copied()
            if not text.strip():
                raise ActionError("Não há texto copiado no computador.")
            return Answer(f"Texto copiado: {len(text)} letras", cut("Texto copiado no computador:\n" + text))
        return Task("Ler o texto copiado no computador", run,
                    "O último texto copiado no computador (Ctrl+C) vai para a IA.")
    raise InvalidAction(f"não sei consultar: {actions.clean(what, 40) or 'vazio'}")


def file_name(name: str) -> str:
    name = actions.clean(name.replace("\\", "/").split("/")[-1], 120)
    if os.path.splitext(name)[1].lower() not in TEXT_FILES or name.startswith("."):
        raise InvalidAction("só salvo arquivos de texto: " + " ".join(TEXT_FILES))
    return name


def _write(data: dict) -> Task:
    text = _text(data, "texto").replace("\r\n", "\n")
    # Um terminal obedeceria a códigos de controle colados.
    text = "".join(ch for ch in text if ch in "\n\t" or ch.isprintable())
    if not text.strip():
        raise InvalidAction("faltou o texto")
    if len(text) > MAX_WRITTEN:
        raise InvalidAction("texto longo demais")
    mode = _text(data, "modo") or "copiar"
    if mode == "copiar":
        def run(computer, step):
            computer.copy(text)
            return Answer("Texto copiado: é só colar com Ctrl+V", "O texto está na área de transferência do computador.")
        return Task("Copiar um texto no computador", run)
    if mode == "colar":
        def run(computer, step):
            computer.paste(text)
            return Answer("Texto colado", "O texto foi colado na janela que estava na frente.")
        return Task("Colar um texto na janela da frente", run, text)
    if mode == "arquivo":
        name = file_name(_text(data, "nome"))

        def run(computer, step):
            saved = computer.save(name, text)
            return Answer(f"Salvo: {os.path.basename(saved)}",
                          f"Salvo no computador, na pasta Documentos\\T-Embed AI, como {os.path.basename(saved)}")
        return Task(f"Salvar {name} no computador", run)
    raise InvalidAction(f"modo desconhecido: {actions.clean(mode, 40)}")


TOOLS = {"agir_no_computador": _act, "ver_tela_do_computador": _see, "consultar_computador": _look,
         "escrever_no_computador": _write}


def read(raw: bytes) -> Task:
    """Confere o pedido inteiro; levanta InvalidAction."""
    try:
        request = json.loads(raw.decode("utf-8"))
        name, data = request["tool"], request["input"]
    except (ValueError, KeyError, TypeError, RecursionError) as error:
        raise InvalidAction("o pedido da placa chegou fora do formato") from error
    if not isinstance(name, str) or name not in TOOLS:
        raise InvalidAction("este T-Embed PC não conhece esse pedido: atualize o programa")
    if not isinstance(data, dict):
        raise InvalidAction("argumentos fora do formato")
    return TOOLS[name](data)
