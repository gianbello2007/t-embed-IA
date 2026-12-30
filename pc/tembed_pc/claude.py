"""Pergunta ao Claude o que fazer quando a frase foge dos pedidos comuns.

Só o texto reconhecido vai para a API: nem o áudio, nem a tela, nem a lista de
programas instalados.  A resposta é um plano na lista fechada de `actions.py`,
validado campo a campo antes de qualquer coisa acontecer.
"""

from __future__ import annotations

import json

import anthropic

from . import actions
from .phrases import Plan

DEFAULT_MODEL = "claude-opus-5-6"
MODELS = {"claude-opus-5-6": "Opus 5.6", "claude-sonnet-5-6": "Sonnet 5.6", "claude-haiku-5-5": "Haiku 5.5"}


class ClaudeError(Exception):
    """Mensagem pronta para mostrar na placa e na janela."""


def _options(table) -> str:
    return ", ".join(f'"{key}"' for key in table)


SYSTEM = f"""Você controla um computador com Windows a partir de um pedido falado em português do Brasil. \
O texto vem de reconhecimento de voz e pode ter palavras trocadas por outras de som parecido; use o contexto para \
entender o que a pessoa quis dizer.

Responda com a lista de ações, na ordem em que devem acontecer, no máximo {actions.MAX_ACTIONS}. Preencha todos os \
campos; deixe "" (ou false, ou 0) nos que a ação não usa.

Ações:
- abrir_app: target = nome do aplicativo como aparece no menu Iniciar.
- abrir_site: target = endereço completo, com https. Use só quando tiver certeza do endereço oficial.
- abrir_primeiro_resultado: text = nome do site. Use quando pedirem um site cujo endereço você não sabe com certeza.
- pesquisar: target = {_options(actions.ENGINES)}; text = o que buscar.
- abrir_pasta: target = {_options(actions.FOLDERS)}.
- digitar: text = texto para digitar na janela ativa, em uma linha; enter = true só se pedirem para enviar ou teclar \
Enter.
- atalho: target = {_options(actions.SHORTCUTS)}.
- midia: target = {_options(actions.MEDIA)}.
- volume: target = {_options(actions.VOLUME)}; em "definir", amount = 0 a 100.
- energia: target = {_options(actions.POWER)}.

browser vale para abrir_site, abrir_primeiro_resultado e pesquisar: {_options(actions.BROWSERS)}, só se a pessoa citar \
o navegador. Não abra o navegador antes com abrir_app: essas ações já o abrem.

Você não vê a tela nem lê páginas, arquivos ou resultados de busca. Se o pedido depender disso, ou não couber nas \
ações, faça só se a parte possível já for útil; senão devolva a lista vazia. Em message, quando a lista estiver \
vazia, diga em uma frase curta, em português, por que não dá ou responda à pergunta; com ações, deixe ""."""

SCHEMA = {
    "type": "object",
    "properties": {
        "actions": {
            "type": "array",
            "items": {
                "type": "object",
                "properties": {
                    "type": {"type": "string", "enum": list(actions.TYPES)},
                    "target": {"type": "string"},
                    "text": {"type": "string"},
                    "browser": {"type": "string", "enum": ["", *actions.BROWSERS]},
                    "enter": {"type": "boolean"},
                    "amount": {"type": "integer"},
                },
                "required": ["type", "target", "text", "browser", "enter", "amount"],
                "additionalProperties": False,
            },
        },
        "message": {"type": "string"},
    },
    "required": ["actions", "message"],
    "additionalProperties": False,
}


def read_plan(raw: str) -> Plan:
    """Transforma a resposta em plano; uma ação inválida derruba o plano
    inteiro, porque executar só o resto faria outra coisa."""
    try:
        data = json.loads(raw)
        listed = data["actions"]
        if len(listed) > actions.MAX_ACTIONS:
            raise ClaudeError("O pedido tem etapas demais. Divida em partes.")
        built = [actions.build(**item) for item in listed]
        message = actions.clean(data["message"], 240)
    except actions.InvalidAction as error:
        raise ClaudeError(f"O plano do Claude não passou na conferência: {error}.") from error
    except (ValueError, KeyError, TypeError) as error:
        raise ClaudeError("O Claude respondeu fora do formato. Tente de novo.") from error
    return Plan(actions.tidy(built), message)


class Claude:
    def __init__(self, api_key: str, model: str = DEFAULT_MODEL, http_client=None) -> None:
        self.model = model
        self.client = anthropic.Anthropic(api_key=api_key, timeout=30.0, max_retries=1, http_client=http_client)

    def plan(self, text: str) -> Plan:
        extra = {}
        if not self.model.startswith("claude-haiku"):
            # Se um filtro de segurança recusar por engano, outro modelo tenta
            # na mesma chamada (o Haiku não tem esse recurso).
            extra = {"betas": ["server-side-fallback-2026-07-01"], "fallbacks": "default"}
        try:
            response = self.client.beta.messages.create(
                model=self.model,
                max_tokens=4000,
                system=SYSTEM,
                messages=[{"role": "user", "content": text}],
                output_config={"effort": "low", "format": {"type": "json_schema", "schema": SCHEMA}},
                **extra,
            )
        except anthropic.AuthenticationError as error:
            raise ClaudeError("A chave do Claude foi recusada. Confira na janela do T-Embed PC.") from error
        except anthropic.PermissionDeniedError as error:
            raise ClaudeError("A chave do Claude não tem acesso a este modelo.") from error
        except anthropic.RateLimitError as error:
            raise ClaudeError("Limite de uso da API do Claude atingido. Espere um pouco.") from error
        except anthropic.APITimeoutError as error:
            raise ClaudeError("O Claude demorou demais para responder.") from error
        except anthropic.APIStatusError as error:
            detail = "saldo ou pedido recusado" if error.status_code == 400 else f"erro {error.status_code}"
            raise ClaudeError(f"A API do Claude não respondeu ({detail}).") from error
        except anthropic.APIConnectionError as error:
            raise ClaudeError("Sem internet no computador para falar com o Claude.") from error
        if response.stop_reason == "refusal":
            raise ClaudeError("O Claude recusou esse pedido.")
        texts = [block.text for block in response.content if block.type == "text"]
        if response.stop_reason != "end_turn" or not texts:
            raise ClaudeError("O Claude não terminou a resposta. Tente de novo.")
        return read_plan(texts[-1])
