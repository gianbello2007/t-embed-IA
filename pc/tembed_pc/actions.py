"""O que o programa sabe fazer no computador.

A lista é fechada: nem a fala, nem o Claude conseguem rodar um comando que não
esteja aqui.  Toda ação passa por `build()`, que valida os campos, e o que mexe
em algo difícil de desfazer (desligar, fechar janela, teclar Enter num texto)
só acontece depois de um "Fazer" na tela da placa.
"""

from __future__ import annotations

from dataclasses import dataclass
from urllib.parse import quote, quote_plus, urlsplit

MAX_ACTIONS = 8
MAX_TEXT = 1000

BROWSERS = {"chrome": "Chrome", "edge": "Edge", "firefox": "Firefox", "brave": "Brave", "opera": "Opera"}

ENGINES = {
    "google": ("Google", "https://www.google.com/search?q={}"),
    "youtube": ("YouTube", "https://www.youtube.com/results?search_query={}"),
    "imagens": ("Google Imagens", "https://www.google.com/search?tbm=isch&q={}"),
    "maps": ("Google Maps", "https://www.google.com/maps/search/{}"),
    "wikipedia": ("Wikipédia", "https://pt.wikipedia.org/w/index.php?search={}"),
    "mercadolivre": ("Mercado Livre", "https://lista.mercadolivre.com.br/{}"),
}

FOLDERS = {
    "downloads": ("Downloads", "shell:Downloads"),
    "documentos": ("Documentos", "shell:Personal"),
    "area de trabalho": ("Área de Trabalho", "shell:Desktop"),
    "imagens": ("Imagens", "shell:My Pictures"),
    "musicas": ("Músicas", "shell:My Music"),
    "videos": ("Vídeos", "shell:My Video"),
    "lixeira": ("Lixeira", "shell:RecycleBinFolder"),
    "computador": ("Este Computador", "shell:MyComputerFolder"),
}

# nome → (descrição, teclas, pede confirmação)
SHORTCUTS = {
    "copiar": ("Copiar", ("ctrl", "c"), False),
    "colar": ("Colar", ("ctrl", "v"), False),
    "recortar": ("Recortar", ("ctrl", "x"), False),
    "desfazer": ("Desfazer", ("ctrl", "z"), False),
    "refazer": ("Refazer", ("ctrl", "y"), False),
    "selecionar tudo": ("Selecionar tudo", ("ctrl", "a"), False),
    "salvar": ("Salvar", ("ctrl", "s"), False),
    "nova aba": ("Abrir uma aba", ("ctrl", "t"), False),
    "fechar aba": ("Fechar a aba", ("ctrl", "w"), False),
    "reabrir aba": ("Reabrir a aba", ("ctrl", "shift", "t"), False),
    "proxima aba": ("Próxima aba", ("ctrl", "tab"), False),
    "aba anterior": ("Aba anterior", ("ctrl", "shift", "tab"), False),
    "atualizar pagina": ("Atualizar a página", ("f5",), False),
    "voltar": ("Voltar", ("alt", "left"), False),
    "avancar": ("Avançar", ("alt", "right"), False),
    "descer": ("Descer a página", ("pagedown",), False),
    "subir": ("Subir a página", ("pageup",), False),
    "tela cheia": ("Tela cheia", ("f11",), False),
    "trocar janela": ("Trocar de janela", ("alt", "tab"), False),
    "mostrar area de trabalho": ("Mostrar a Área de Trabalho", ("win", "d"), False),
    "maximizar": ("Maximizar a janela", ("win", "up"), False),
    "captura de tela": ("Capturar a tela", ("win", "printscreen"), False),
    "esc": ("Teclar Esc", ("esc",), False),
    "enter": ("Teclar Enter", ("enter",), True),
    "fechar janela": ("Fechar a janela", ("alt", "f4"), True),
}

MEDIA = {
    "tocar ou pausar": ("Tocar ou pausar", "playpause"),
    "proxima": ("Próxima faixa", "nexttrack"),
    "anterior": ("Faixa anterior", "prevtrack"),
}

VOLUME = {
    "aumentar": "Aumentar o volume",
    "diminuir": "Diminuir o volume",
    "mudo": "Tirar ou devolver o som",
    "definir": "Volume em {}%",
}

POWER = {
    "desligar": ("Desligar o computador em 30 segundos", True),
    "reiniciar": ("Reiniciar o computador em 30 segundos", True),
    "suspender": ("Suspender o computador", True),
    "cancelar desligamento": ("Cancelar o desligamento", False),
    "bloquear": ("Bloquear a tela", False),
}

TYPES = ("abrir_app", "abrir_site", "abrir_primeiro_resultado", "pesquisar", "abrir_pasta", "digitar", "atalho",
         "midia", "volume", "energia")


class ActionError(Exception):
    """O computador não conseguiu; mensagem pronta para mostrar."""


class InvalidAction(ValueError):
    """A ação não existe ou tem um campo que não passa na validação."""


@dataclass(frozen=True)
class Action:
    type: str
    target: str = ""       # app, URL, pasta, atalho, faixa, modo do volume ou da energia
    text: str = ""         # busca ou texto para digitar
    browser: str = ""      # chave de BROWSERS; vazio = navegador padrão
    enter: bool = False    # só em "digitar"
    amount: int = 0        # só em "volume"

    @property
    def label(self) -> str:
        where = f" no {BROWSERS[self.browser]}" if self.browser else ""
        if self.type == "abrir_app":
            return f"Abrir {self.target}"
        if self.type == "abrir_site":
            return f"Entrar em {urlsplit(self.target).hostname or self.target}{where}"
        if self.type == "abrir_primeiro_resultado":
            return f"Entrar no site: {self.text}{where}"
        if self.type == "pesquisar":
            return f"Pesquisar “{self.text}” no {ENGINES[self.target][0]}{where}"
        if self.type == "abrir_pasta":
            return f"Abrir a pasta {FOLDERS[self.target][0]}"
        if self.type == "digitar":
            return f"Digitar “{self.text}”" + (" e teclar Enter" if self.enter else "")
        if self.type == "atalho":
            return SHORTCUTS[self.target][0]
        if self.type == "midia":
            return MEDIA[self.target][0]
        if self.type == "volume":
            return VOLUME[self.target].format(self.amount)
        return POWER[self.target][0]

    @property
    def needs_confirmation(self) -> bool:
        if self.type == "digitar":
            return self.enter
        if self.type == "atalho":
            return SHORTCUTS[self.target][2]
        if self.type == "energia":
            return POWER[self.target][1]
        return False

    @property
    def url(self) -> str:
        """Endereço das ações que abrem o navegador; vazio nas outras."""
        if self.type == "abrir_site":
            return self.target
        if self.type == "pesquisar":
            pattern = ENGINES[self.target][1]
            return pattern.format(quote(self.text, safe="") if pattern.endswith("/{}") else quote_plus(self.text))
        if self.type == "abrir_primeiro_resultado":
            # A barra invertida é o atalho do DuckDuckGo para o primeiro resultado.
            return "https://duckduckgo.com/?q=" + quote_plus("\\" + self.text)
        return ""


def clean(text: str, limit: int = MAX_TEXT) -> str:
    """Uma linha só: uma quebra de linha digitada valeria por um Enter."""
    text = "".join(ch if ch.isprintable() else " " for ch in str(text))
    return " ".join(text.split())[:limit]


def web_url(value: str) -> str:
    value = clean(value, 2000).replace(" ", "")
    if "://" not in value:
        value = "https://" + value
    try:
        parts = urlsplit(value)
        host = parts.hostname or ""
        parts.port  # levanta ValueError se a porta for inválida
    except ValueError as error:
        raise InvalidAction("endereço inválido") from error
    if parts.scheme.lower() not in ("http", "https"):
        raise InvalidAction("só abro endereços http e https")
    if parts.username is not None or not host or ("." not in host and host != "localhost"):
        raise InvalidAction("endereço inválido")
    return value


def _choice(value: str, options, what: str) -> str:
    value = clean(value).lower()
    if value not in options:
        raise InvalidAction(f"{what} desconhecido: {value or 'vazio'}")
    return value


def build(type: str, target: str = "", text: str = "", browser: str = "", enter: bool = False,
          amount: int = 0) -> Action:
    """Valida os campos e devolve a ação; levanta InvalidAction."""
    if type not in TYPES:
        raise InvalidAction(f"ação desconhecida: {type}")
    browser = _choice(browser, BROWSERS, "navegador") if browser else ""
    text = clean(text)
    if type == "abrir_app":
        name = clean(target, 80)
        if not name:
            raise InvalidAction("faltou o nome do aplicativo")
        return Action(type, target=name)
    if type == "abrir_site":
        return Action(type, target=web_url(target), browser=browser)
    if type in ("pesquisar", "abrir_primeiro_resultado", "digitar") and not text:
        raise InvalidAction("faltou o texto")
    if type == "pesquisar":
        return Action(type, target=_choice(target or "google", ENGINES, "site de busca"), text=text, browser=browser)
    if type == "abrir_primeiro_resultado":
        return Action(type, text=text, browser=browser)
    if type == "digitar":
        return Action(type, text=text, enter=bool(enter))
    if type == "volume":
        mode = _choice(target, VOLUME, "ajuste de volume")
        return Action(type, target=mode, amount=max(0, min(100, int(amount))))
    table, what = {"abrir_pasta": (FOLDERS, "pasta"), "atalho": (SHORTCUTS, "atalho"), "midia": (MEDIA, "comando de mídia"),
                   "energia": (POWER, "comando de energia")}[type]
    return Action(type, target=_choice(target, table, what))


def browser_key(app_name: str) -> str:
    """"Google Chrome" → "chrome"; vazio se não for um navegador."""
    words = app_name.lower().split()
    return next((key for key in BROWSERS if key in words), "")


def tidy(actions: list[Action]) -> list[Action]:
    """"Abra o Chrome e pesquise X" vira só a busca no Chrome: abrir o
    navegador antes deixaria uma janela vazia sobrando."""
    result: list[Action] = []
    browser = ""
    for index, action in enumerate(actions):
        if action.type == "abrir_app" and browser_key(action.target):
            following = actions[index + 1] if index + 1 < len(actions) else None
            if following is not None and following.url:
                browser = browser_key(action.target)
                continue
        if action.url and not action.browser and browser:
            action = Action(action.type, action.target, action.text, browser)
        elif not action.url:
            browser = ""
        result.append(action)
    return result
