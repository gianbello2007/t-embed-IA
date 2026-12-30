"""Executa as ações no Windows: aplicativos, navegador, teclado e energia."""

from __future__ import annotations

import ctypes
import difflib
import json
import os
import subprocess
import time
import winreg
from ctypes import wintypes

from .actions import FOLDERS, SHORTCUTS, Action, browser_key
from .phrases import fold

NO_WINDOW = subprocess.CREATE_NO_WINDOW

user32 = ctypes.WinDLL("user32", use_last_error=True)

KEYS = {
    "ctrl": 0x11, "shift": 0x10, "alt": 0x12, "win": 0x5B, "enter": 0x0D, "tab": 0x09, "esc": 0x1B, "left": 0x25,
    "up": 0x26, "right": 0x27, "down": 0x28, "pageup": 0x21, "pagedown": 0x22, "printscreen": 0x2C, "f4": 0x73,
    "f5": 0x74, "f11": 0x7A, "mute": 0xAD, "volumedown": 0xAE, "volumeup": 0xAF, "nexttrack": 0xB0,
    "prevtrack": 0xB1, "playpause": 0xB3,
}
# Teclas que o Windows só entende direito com a marca de "estendida".
EXTENDED = {0x5B, 0x25, 0x26, 0x27, 0x28, 0x21, 0x22, 0x2C, 0xAD, 0xAE, 0xAF, 0xB0, 0xB1, 0xB3}

# Como as pessoas falam → como aparece no menu Iniciar (português ou inglês).
SPOKEN = {
    "bloco de notas": ("Bloco de Notas", "Notepad"), "calculadora": ("Calculadora", "Calculator"),
    "configuracoes": ("Configurações", "Settings"), "configuracao": ("Configurações", "Settings"),
    "explorador de arquivos": ("Explorador de Arquivos", "File Explorer"),
    "gerenciador de tarefas": ("Gerenciador de Tarefas", "Task Manager"),
    "painel de controle": ("Painel de Controle", "Control Panel"), "camera": ("Câmera", "Camera"),
    "chrome": ("Google Chrome",), "edge": ("Microsoft Edge",), "vs code": ("Visual Studio Code",),
    "vscode": ("Visual Studio Code",), "code": ("Visual Studio Code",), "zap": ("WhatsApp",),
    "whats": ("WhatsApp",), "ferramenta de captura": ("Ferramenta de Captura", "Snipping Tool"),
    "loja": ("Microsoft Store",), "calendario": ("Calendário", "Calendar"), "relogio": ("Relógio", "Clock"),
    "terminal": ("Terminal", "Windows Terminal"), "prompt de comando": ("Prompt de Comando", "Command Prompt"),
}


class ActionError(Exception):
    """Mensagem pronta para mostrar na placa e na janela."""


# ------------------------------------------------------------------ teclado

class _KeyInput(ctypes.Structure):
    _fields_ = [("vk", wintypes.WORD), ("scan", wintypes.WORD), ("flags", wintypes.DWORD), ("time", wintypes.DWORD),
                ("extra", ctypes.c_size_t)]


class _MouseInput(ctypes.Structure):  # só para o tamanho certo da união
    _fields_ = [("dx", wintypes.LONG), ("dy", wintypes.LONG), ("data", wintypes.DWORD), ("flags", wintypes.DWORD),
                ("time", wintypes.DWORD), ("extra", ctypes.c_size_t)]


class _Union(ctypes.Union):
    _fields_ = [("key", _KeyInput), ("mouse", _MouseInput)]


class _Input(ctypes.Structure):
    _fields_ = [("type", wintypes.DWORD), ("union", _Union)]


KEY_UP, UNICODE, EXTENDED_FLAG = 0x0002, 0x0004, 0x0001


def _send(events: list[tuple[int, int, int]]) -> None:
    array = (_Input * len(events))()
    for item, (vk, scan, flags) in zip(array, events):
        item.type = 1
        item.union.key = _KeyInput(vk, scan, flags, 0, 0)
    if user32.SendInput(len(events), array, ctypes.sizeof(_Input)) != len(events):
        # Janelas de administrador e a tela de bloqueio recusam teclas.
        raise ActionError("O Windows não deixou teclar nesta janela.")


def _code(key: str) -> int:
    return KEYS[key] if key in KEYS else ord(key.upper())


def press(*keys: str) -> None:
    codes = [_code(key) for key in keys]
    flags = [EXTENDED_FLAG if code in EXTENDED else 0 for code in codes]
    down = [(code, 0, flag) for code, flag in zip(codes, flags)]
    up = [(code, 0, flag | KEY_UP) for code, flag in zip(codes, flags)]
    _send(down + up[::-1])


def type_text(text: str) -> None:
    raw = text.encode("utf-16-le")
    for i in range(0, len(raw), 2):
        unit = int.from_bytes(raw[i:i + 2], "little")
        _send([(0, unit, UNICODE), (0, unit, UNICODE | KEY_UP)])
        time.sleep(0.004)  # alguns programas perdem letras coladas demais


def window_title(handle: int) -> str:
    buffer = ctypes.create_unicode_buffer(512)
    user32.GetWindowTextW(handle, buffer, len(buffer))
    return buffer.value


def wait_new_window(before: int, app: str, limit: float = 6.0) -> None:
    """Espera a janela do aplicativo vir para a frente antes de teclar nela."""
    deadline = time.monotonic() + limit
    while time.monotonic() < deadline:
        current = user32.GetForegroundWindow()
        if current and current != before:
            time.sleep(0.5)
            return
        time.sleep(0.1)
    if fold(app).split()[-1] in fold(window_title(user32.GetForegroundWindow())):
        return  # já estava aberto e na frente
    raise ActionError("O programa não abriu a tempo, então não digitei nada.")


# ------------------------------------------------------------------ programas

def browser_path(key: str) -> str:
    exe = {"chrome": "chrome.exe", "edge": "msedge.exe", "firefox": "firefox.exe", "brave": "brave.exe",
           "opera": "opera.exe"}[key]
    for root in (winreg.HKEY_CURRENT_USER, winreg.HKEY_LOCAL_MACHINE):
        try:
            path = winreg.QueryValue(root, rf"SOFTWARE\Microsoft\Windows\CurrentVersion\App Paths\{exe}")
        except OSError:
            continue
        path = os.path.expandvars(path.strip('"'))
        if os.path.isfile(path):
            return path
    return ""


def best_match(name: str, names) -> str:
    """O aplicativo instalado que corresponde ao nome falado, ou ""."""
    wanted = fold(name).strip()
    if not wanted:
        return ""
    folded = {fold(candidate): candidate for candidate in names}
    for alias in SPOKEN.get(wanted, ()):
        if fold(alias) in folded:
            return folded[fold(alias)]
    if wanted in folded:
        return folded[wanted]
    # "word" → "Word 2021"; o nome mais curto evita "Desinstalar Word".
    words = wanted.split()
    skip = ("desinstalar", "uninstall", "ajuda", "help", "leia-me", "readme")
    partial = [key for key in folded if all(word in key.replace("-", " ").split() for word in words)
               and not any(bad in key for bad in skip)]
    if partial:
        return folded[min(partial, key=len)]
    # Escrita diferente da fala ("notpad"), só com muita semelhança.
    close = difflib.get_close_matches(wanted, [k for k in folded if not any(b in k for b in skip)], 1, 0.84)
    return folded[close[0]] if close else ""


class Computer:
    def __init__(self) -> None:
        self.apps: dict[str, str] = {}  # nome no menu Iniciar → AppID
        self._opened: tuple[int, str] | None = None  # janela que estava na frente, aplicativo

    def refresh(self) -> None:
        """Lê os aplicativos do menu Iniciar (programas e apps da loja)."""
        script = ("[Console]::OutputEncoding=[Text.Encoding]::UTF8;"
                  "Get-StartApps | Select-Object Name,AppID | ConvertTo-Json -Compress")
        try:
            raw = subprocess.run(["powershell.exe", "-NoProfile", "-NonInteractive", "-Command", script],
                                 capture_output=True, timeout=60, creationflags=NO_WINDOW, check=True).stdout
            listed = json.loads(raw.decode("utf-8-sig") or "[]")
        except (OSError, subprocess.SubprocessError, ValueError):
            return  # mantém a lista anterior
        if isinstance(listed, dict):  # um só item não vira lista no PowerShell
            listed = [listed]
        self.apps = {item["Name"]: item["AppID"] for item in listed if item.get("Name") and item.get("AppID")}

    def find_app(self, name: str) -> str:
        return best_match(name, self.apps)

    def start(self) -> None:
        """Começo de um pedido."""
        self._opened = None

    def run(self, action: Action) -> None:
        try:
            self._run(action)
        except OSError as error:
            raise ActionError(f"O Windows não conseguiu: {action.label}.") from error

    def _run(self, action: Action) -> None:
        if action.type == "abrir_app":
            self._open_app(action.target)
        elif action.url:
            self._open_url(action.url, action.browser)
        elif action.type == "abrir_pasta":
            os.startfile(FOLDERS[action.target][1])
        elif action.type == "digitar":
            self.settle()
            type_text(action.text)
            if action.enter:
                time.sleep(0.1)
                press("enter")
        elif action.type == "atalho":
            self.settle()
            press(*SHORTCUTS[action.target][1])
        elif action.type == "midia":
            press({"tocar ou pausar": "playpause", "proxima": "nexttrack", "anterior": "prevtrack"}[action.target])
        elif action.type == "volume":
            self._volume(action.target, action.amount)
        elif action.type == "energia":
            self._power(action.target)

    def _open_app(self, name: str) -> None:
        app = self.find_app(name)
        if not app:
            self.refresh()  # pode ter sido instalado agora
            app = self.find_app(name)
        if not app:
            key = browser_key(name)
            if key and browser_path(key):
                subprocess.Popen([browser_path(key)])
                return
            raise ActionError(f"Não achei “{name}” no menu Iniciar.")
        before = user32.GetForegroundWindow()
        os.startfile("shell:AppsFolder\\" + self.apps[app])
        self._opened = (before, app)

    def settle(self) -> None:
        """Antes de teclar: espera a janela do aplicativo aberto neste pedido."""
        if self._opened is not None:
            (before, app), self._opened = self._opened, None
            wait_new_window(before, app)

    def _open_url(self, url: str, browser: str) -> None:
        if browser:
            path = browser_path(browser)
            if not path:
                raise ActionError(f"O navegador {browser} não está instalado.")
            subprocess.Popen([path, url])
        else:
            os.startfile(url)

    def _volume(self, mode: str, amount: int) -> None:
        # Cada toque nas teclas de volume muda 2%.
        if mode == "mudo":
            press("mute")
        elif mode == "definir":
            for _ in range(50):
                press("volumedown")
            for _ in range(round(amount / 2)):
                press("volumeup")
        else:
            for _ in range(5):
                press("volumeup" if mode == "aumentar" else "volumedown")

    def _power(self, mode: str) -> None:
        if mode == "bloquear":
            if not user32.LockWorkStation():
                raise ActionError("O Windows não deixou bloquear a tela.")
            return
        if mode == "suspender":
            ctypes.WinDLL("powrprof").SetSuspendState(False, False, False)
            return
        shutdown = os.path.join(os.environ.get("SystemRoot", r"C:\Windows"), "System32", "shutdown.exe")
        args = {"desligar": ["/s", "/t", "30"], "reiniciar": ["/r", "/t", "30"], "cancelar desligamento": ["/a"]}[mode]
        done = subprocess.run([shutdown, *args], creationflags=NO_WINDOW, capture_output=True)
        if done.returncode != 0:
            raise ActionError("Não havia desligamento marcado." if args == ["/a"]
                              else "O Windows não aceitou o desligamento.")
