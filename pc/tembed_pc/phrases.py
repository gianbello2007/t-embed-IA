"""Entende os pedidos comuns em português sem internet e sem chave.

`understand()` só devolve um plano quando reconhece a frase inteira.  Qualquer
pedaço que sobre faz a frase ir para o Claude (tembed_pc/claude.py), porque
adivinhar aqui faria a coisa errada no computador.
"""

from __future__ import annotations

import re
import unicodedata
from dataclasses import dataclass, field

from . import actions
from .actions import Action, build


@dataclass
class Plan:
    actions: list[Action] = field(default_factory=list)
    message: str = ""     # o que dizer quando não há nada a fazer
    certain: bool = True  # False: o Claude, se houver chave, decide melhor


SITES = {
    "youtube": "https://www.youtube.com", "gmail": "https://mail.google.com", "google": "https://www.google.com",
    "google drive": "https://drive.google.com", "drive": "https://drive.google.com",
    "google maps": "https://www.google.com/maps", "google agenda": "https://calendar.google.com",
    "google tradutor": "https://translate.google.com", "google fotos": "https://photos.google.com",
    "whatsapp web": "https://web.whatsapp.com", "instagram": "https://www.instagram.com",
    "facebook": "https://www.facebook.com", "twitter": "https://x.com", "x": "https://x.com",
    "tiktok": "https://www.tiktok.com", "twitch": "https://www.twitch.tv", "reddit": "https://www.reddit.com",
    "linkedin": "https://www.linkedin.com", "pinterest": "https://www.pinterest.com",
    "netflix": "https://www.netflix.com", "prime video": "https://www.primevideo.com",
    "disney plus": "https://www.disneyplus.com", "globoplay": "https://globoplay.globo.com",
    "g1": "https://g1.globo.com", "ge": "https://ge.globo.com", "uol": "https://www.uol.com.br",
    "wikipedia": "https://pt.wikipedia.org", "github": "https://github.com", "claude": "https://claude.ai",
    "chatgpt": "https://chatgpt.com", "gemini": "https://gemini.google.com", "notion": "https://www.notion.so",
    "mercado livre": "https://www.mercadolivre.com.br", "amazon": "https://www.amazon.com.br",
    "shopee": "https://shopee.com.br", "aliexpress": "https://pt.aliexpress.com", "olx": "https://www.olx.com.br",
    "magazine luiza": "https://www.magazineluiza.com.br", "ifood": "https://www.ifood.com.br",
    "canva": "https://www.canva.com", "outlook": "https://outlook.live.com", "spotify web": "https://open.spotify.com",
}

ENGINE_NAMES = {"google": "google", "youtube": "youtube", "you tube": "youtube", "google imagens": "imagens",
                "google maps": "maps", "maps": "maps", "mapa": "maps", "wikipedia": "wikipedia",
                "mercado livre": "mercadolivre"}

SHORTCUT_WORDS = {
    "copiar": "copia|copie|copiar", "colar": "cola|cole|colar", "recortar": "recorta|recorte|recortar",
    "desfazer": "desfaz|desfaca|desfazer", "refazer": "refaz|refaca|refazer",
    "selecionar tudo": "seleciona(r)? tudo|selecione tudo", "salvar": "salva(r)?|salve",
    "nova aba": "(abr[aei]r? )?(uma )?nova aba|abr[aei]r? (uma )?aba nova|abr[aei]r? uma aba",
    "fechar aba": "fech[aei]r? (a |essa |esta )?aba", "reabrir aba": "reabr[aei]r? (a )?(ultima )?aba",
    "proxima aba": "proxima aba", "aba anterior": "aba anterior",
    "atualizar pagina": "(atualiz(a|e|ar)|recarreg(a|ue|ar)) (a |essa |esta )?pagina",
    "voltar": "volt(a|e|ar)( (a |uma )?pagina)?", "avancar": "avanc(a|e|ar)( (a |uma )?pagina)?",
    "descer": "desc(a|e|er)( (a |essa |esta )?pagina)?", "subir": "s(o|u)b(a|e|ir)( (a |essa |esta )?pagina)?",
    "tela cheia": "(coloc(a|que|ar) em )?tela cheia", "trocar janela": "(troc(a|ar|que)|mud(a|ar|e)) (de |a )?janela",
    "mostrar area de trabalho": "mostr(a|e|ar) a area de trabalho|minimiz(a|e|ar) (tudo|todas as janelas)",
    "maximizar": "maximiz(a|e|ar)( a janela)?",
    "captura de tela": "(tir(a|e|ar)|faz(er)?|faca) (um |uma )?(print|captura)( (da|de) tela)?|captur(a|e|ar) a tela",
    "fechar janela": "fech(a|e|ar) (a |essa |esta )?(janela|programa|aplicativo)",
}

MEDIA_WORDS = {
    "tocar ou pausar": "(paus(a|e|ar)|toc(a|ar)|toque|continu(a|e|ar)|despaus(a|e|ar)|par(a|e|ar))"
                       "( (a |o )?(musica|video|som|faixa))",
    "proxima": "(pul(a|e|ar) (a |essa |esta )?(musica|faixa)|((passa(r)?|toc(a|ar)|toque) (para )?(a )?)?proxima (musica|faixa))",
    "anterior": "(volt(a|e|ar) (a |uma )?(musica|faixa)|(musica|faixa) anterior)",
}

POWER_WORDS = {
    "cancelar desligamento": "cancel(a|e|ar) (o )?(desligamento|reinicio)|nao deslig(a|ue|ar)( (o )?(computador|pc))?",
    "desligar": "deslig(a|ue|ar) (o |meu |o meu )?(computador|pc|notebook)",
    "reiniciar": "reinici(a|e|ar) (o |meu |o meu )?(computador|pc|notebook)",
    "suspender": "(suspend(e|a|er)|coloc(a|que|ar)) (o |meu |o meu )?(computador|pc|notebook)( para dormir| em repouso)?",
    "bloquear": "(bloque(ia|ie|ar)|tranc(a|ar)|tranque) (a |o |meu |o meu )?(tela|computador|pc|notebook)",
}

NUMBER_WORDS = {"zero": 0, "dez": 10, "vinte": 20, "trinta": 30, "quarenta": 40, "cinquenta": 50, "sessenta": 60,
                "setenta": 70, "oitenta": 80, "noventa": 90, "cem": 100, "maximo": 100, "metade": 50}

OPEN = r"(?:abr(?:a|e|ir|i)|inici(?:a|e|ar)|execut(?:a|e|ar))"
GO = (r"(?:(?:entr(?:a|e|ar)|v(?:a|ai|amos)|ir|naveg(?:a|ue|ar)) (?:em|no|na|nos|nas|ao|a|para|pro|pra|para o|para a)"
      r"|acess(?:a|e|ar)|visit(?:a|e|ar))")
SEARCH = r"(?:pesquis(?:a|e|ar)|procur(?:a|e|ar)|busc(?:a|ar)|busque)"
TYPE = r"(?:digit(?:a|e|ar)|escrev(?:a|e|er))"
VERBS = (rf"(?:{OPEN}|{GO}|{SEARCH}|{TYPE}|fech|paus|toc|toque|pul(?:a|e)|aument|diminu|abaix|coloc|deslig|reinici|"
         r"bloque|tir(?:a|e) (?:um )?print|salv|copi|col(?:a|e)\b|maximiz|minimiz|atualiz|recarreg|suspend|mut)")
SPLIT = re.compile(rf"(?:\s*[,.;]\s*|\s+)(?:(?:e|depois|entao|ai|em seguida)\s+)*(?=\b{VERBS})")
FILLER = re.compile(
    r"^(?:(?:oi|ola|ei|claude|por favor|por gentileza|agora|entao|ai|e|eu quero|eu queria|eu gostaria|quero|queria|"
    r"gostaria|preciso|voce pode|voce poderia|pode|poderia|consegue|que voce|que|de|para mim|pra mim)[\s,]+)+")
TAIL = re.compile(r"[\s,]*(?:por favor|por gentileza|para mim|pra mim|obrigad[oa]|ai|tambem)$")


def fold(text: str) -> str:
    """Minúsculas e sem acento, com o mesmo comprimento do original."""
    out = []
    for ch in unicodedata.normalize("NFC", text):
        base = unicodedata.normalize("NFD", ch)[0].lower()
        out.append(base if len(base) == 1 else ch)
    return "".join(out)


def _strip(original: str) -> str:
    text = original.strip(" \t.,;!?")
    while True:
        folded = fold(text)
        head = FILLER.match(folded + " ")
        start = min(head.end(), len(text)) if head else 0
        tail = TAIL.search(folded, start)
        end = tail.start() if tail else len(text)
        shorter = text[start:end].strip(" \t.,;!?")
        if shorter == text:
            return text
        text = shorter


def _clauses(text: str) -> list[str]:
    folded = fold(text)
    pieces, start = [], 0
    for match in SPLIT.finditer(folded):
        # Sem conector ("abra o chrome pesquise gatos") só vale depois de um
        # pedido completo; "como abrir uma conta" não pode virar dois pedidos.
        connector = match.group(0).strip()
        if not connector or match.start() == 0:
            continue
        pieces.append(text[start:match.start()])
        start = match.end()
    pieces.append(text[start:])
    return [piece for piece in (_strip(p) for p in pieces) if piece]


def _article(folded: str) -> int:
    match = re.match(r"(?:o|a|os|as|um|uma|meu|minha|no|na)\s+(?:(?:site|pagina)\s+(?:do|da|de|dos|das)?\s*)?|"
                     r"(?:site|pagina)\s+(?:do|da|de|dos|das)?\s*", folded)
    return match.end() if match else 0


def _domain(folded: str) -> str:
    """"globo ponto com ponto br" → "globo.com.br"."""
    value = re.sub(r"\s*\bponto\b\s*", ".", folded)
    value = re.sub(r"\s*\bbarra\b\s*", "/", value).replace("arroba", "@")
    value = re.sub(r"^(?:https?://|w{3}\.)", "", value.strip())
    if re.fullmatch(r"[a-z0-9-]+(?:\.[a-z0-9-]+)*\.[a-z]{2,}(?:/[\w./-]*)?", value):
        return "https://" + value
    return ""


def _browser_tail(text: str) -> tuple[str, str]:
    """Tira "no Chrome" do fim; "no navegador" (que o
    reconhecimento às vezes ouve como "do navegador") cai no navegador padrão."""
    folded = fold(text)
    names = "|".join(actions.BROWSERS)
    match = re.search(rf"\s+(?:(?:n|pel)[oa]\s+(?:google\s+)?(?:({names})|navegador|internet)|do navegador)$", folded)
    if not match:
        return text, ""
    return text[:match.start()].rstrip(" ,"), match.group(1) or ""


def _site(name: str, browser: str) -> tuple[Action, bool]:
    folded = fold(name).strip()
    url = SITES.get(folded) or SITES.get(folded.replace(" ", "")) or _domain(folded)
    if url:
        return build("abrir_site", url, browser=browser), True
    if re.search(r"\b(?:resultado|link|item|opcao|aba|janela)s?\b", folded):
        raise actions.InvalidAction("depende do que está na tela")
    return build("abrir_primeiro_resultado", text=name, browser=browser), False


def _volume(folded: str) -> Action | None:
    if re.fullmatch(r"(?:mut(?:a|e|ar)|silenci(?:a|e|ar)|tir(?:a|e|ar) o som|deix(?:a|e|ar) mudo)"
                    r"(?: o (?:som|volume|computador|pc))?", folded):
        return build("volume", "mudo")
    level = re.search(r"(?:volume|som)\s+(?:em|para|pra|no|na|a)\s+(?:o\s+|a\s+)?(\d{1,3}|\w+)"
                      r"(?:\s*%|\s+por\s*cento)?$", folded)
    if level:
        value = level.group(1)
        amount = int(value) if value.isdigit() else NUMBER_WORDS.get(value)
        return build("volume", "definir", amount=amount) if amount is not None and amount <= 100 else None
    if re.fullmatch(r"(?:aument(?:a|e|ar)|sub(?:a|ir)|sobe) (?:o )?(?:volume|som)(?: um pouco)?", folded):
        return build("volume", "aumentar")
    if re.fullmatch(r"(?:diminu(?:a|i|ir)|abaix(?:a|e|ar)|baix(?:a|e|ar)) (?:o )?(?:volume|som)(?: um pouco)?", folded):
        return build("volume", "diminuir")
    return None


def _clause(text: str, find_app) -> tuple[Action, bool] | None:
    folded = fold(text)
    volume = _volume(folded)
    if volume:
        return volume, True
    for table, kind in ((POWER_WORDS, "energia"), (MEDIA_WORDS, "midia"), (SHORTCUT_WORDS, "atalho")):
        for name, pattern in table.items():
            if re.fullmatch(pattern, folded):
                return build(kind, name), True

    match = re.match(rf"{SEARCH}\s+(?:(?:por|sobre)\s+)?", folded)
    if match:
        rest, browser = _browser_tail(text[match.end():])
        engine = "google"
        inside = fold(rest)
        for spoken, key in sorted(ENGINE_NAMES.items(), key=lambda item: -len(item[0])):
            tail = re.search(rf"\s+n[oa]\s+{spoken}$", inside)
            head = re.match(rf"n[oa]\s+{spoken}\s+(?:(?:por|sobre)\s+)?", inside)
            if tail:
                rest, engine = rest[:tail.start()], key
            elif head:
                rest, engine = rest[head.end():], key
            else:
                continue
            break
        return (build("pesquisar", engine, rest, browser), True) if rest.strip() else None

    match = re.match(rf"{GO}\s+", folded)
    if match:
        rest, browser = _browser_tail(text[match.end():])
        rest = rest[_article(fold(rest)):]
        return _site(rest, browser) if rest else None

    match = re.match(rf"{OPEN}\s+", folded)
    if match:
        rest = text[match.end():]
        inside = fold(rest)
        folder = re.fullmatch(r"(?:a |o |minha |meu |meus |minhas |os |as )?(?:pasta |diretorio )?"
                              r"(?:de |do |da |dos |das )?(?:meus |minhas )?(.+)", inside)
        name = folder.group(1) if folder else ""
        name = {"fotos": "imagens", "download": "downloads", "este computador": "computador",
                "meu computador": "computador", "musica": "musicas"}.get(name, name)
        if name in actions.FOLDERS and ("pasta" in inside or name in ("downloads", "area de trabalho", "lixeira",
                                                                       "documentos", "computador")):
            return build("abrir_pasta", name), True
        is_site = re.match(r"(?:o |a )?(?:site|pagina)\b", inside) is not None
        rest, browser = _browser_tail(rest)
        rest = rest[_article(fold(rest)):]
        rest = re.sub(r"^(?:aplicativo|app|programa|navegador)\s+(?:do\s+|da\s+|de\s+)?(?=\S)", "", rest, flags=re.I)
        if not rest:
            return None
        if not is_site and not browser:
            app = find_app(rest)
            if app:
                return build("abrir_app", app), True
        action, known = _site(rest, browser)
        return (action, known) if is_site or known else None

    match = re.match(rf"{TYPE}\s+", folded)
    if match:
        rest = text[match.end():]
        enter = re.search(r"\s+e\s+(?:aperte|tecle|de|da|envi[ae]|mand[ae])(?:\s+(?:o\s+)?enter)?$", fold(rest))
        if enter:
            rest = rest[:enter.start()]
        return (build("digitar", text=rest, enter=enter is not None), True) if rest else None
    return None


def understand(text: str, find_app) -> Plan | None:
    """`find_app(nome)` devolve o nome do aplicativo instalado, ou ""."""
    text = unicodedata.normalize("NFC", _strip(unicodedata.normalize("NFC", text)))
    if not text:
        return None
    # Um texto ditado pode conter qualquer verbo ("escreva abra a porta").
    pieces = [text] if re.match(rf"{TYPE}\s", fold(text)) else _clauses(text)
    plan = Plan()
    for piece in pieces:
        try:
            found = _clause(piece, find_app)
        except actions.InvalidAction:
            return None
        if found is None:
            return None
        plan.actions.append(found[0])
        plan.certain = plan.certain and found[1]
    if len(plan.actions) > actions.MAX_ACTIONS:
        return None
    plan.actions = actions.tidy(plan.actions)
    return plan
