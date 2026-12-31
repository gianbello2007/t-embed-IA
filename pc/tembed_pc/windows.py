"""Executa as ações no Windows: aplicativos, navegador, teclado e energia."""

from __future__ import annotations

import ctypes
import difflib
import io
import json
import os
import platform
import shutil
import subprocess
import time
import winreg
from ctypes import wintypes

from .actions import FOLDERS, SHORTCUTS, Action, ActionError, browser_key
from .link import MAX_DATA_BYTES, rx
from .phrases import fold

NO_WINDOW = subprocess.CREATE_NO_WINDOW
SCREEN_SIDE = 1568  # o Claude reduz imagens maiores que isso

user32 = ctypes.WinDLL("user32", use_last_error=True)
kernel32 = ctypes.WinDLL("kernel32", use_last_error=True)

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


# ------------------------------------------------------------------ texto copiado

UNICODE_TEXT = 13  # CF_UNICODETEXT
# Gerenciadores de senhas marcam assim o que copiam, para nenhum programa guardar.
SECRET_FORMAT = "ExcludeClipboardContentFromMonitorProcessing"

user32.CreateWindowExW.argtypes = [wintypes.DWORD, wintypes.LPCWSTR, wintypes.LPCWSTR, wintypes.DWORD,
                                   *[ctypes.c_int] * 4, wintypes.HWND, wintypes.HANDLE, wintypes.HANDLE, wintypes.LPVOID]
user32.CreateWindowExW.restype = wintypes.HWND
user32.DestroyWindow.argtypes = [wintypes.HWND]
user32.OpenClipboard.argtypes = [wintypes.HWND]
user32.GetClipboardData.argtypes = [wintypes.UINT]
user32.GetClipboardData.restype = wintypes.HANDLE
user32.SetClipboardData.argtypes = [wintypes.UINT, wintypes.HANDLE]
user32.SetClipboardData.restype = wintypes.HANDLE
user32.RegisterClipboardFormatW.argtypes = [wintypes.LPCWSTR]
kernel32.GlobalAlloc.argtypes = [wintypes.UINT, ctypes.c_size_t]
kernel32.GlobalAlloc.restype = wintypes.HGLOBAL
kernel32.GlobalLock.argtypes = [wintypes.HGLOBAL]
kernel32.GlobalLock.restype = wintypes.LPVOID
kernel32.GlobalUnlock.argtypes = [wintypes.HGLOBAL]
kernel32.GlobalFree.argtypes = [wintypes.HGLOBAL]


class _Clipboard:
    def __enter__(self):
        # Sem uma janela dona, o Windows pode recusar SetClipboardData.
        self.window = user32.CreateWindowExW(0, "STATIC", None, 0, 0, 0, 0, 0, None, None, None, None)
        for _ in range(20):  # outro programa pode estar usando
            if user32.OpenClipboard(self.window):
                return self
            time.sleep(0.05)
        user32.DestroyWindow(self.window)
        raise ActionError("O Windows não deixou usar a área de transferência.")

    def __exit__(self, *error):
        user32.CloseClipboard()
        user32.DestroyWindow(self.window)


def copied_text() -> str:
    with _Clipboard():
        if user32.IsClipboardFormatAvailable(user32.RegisterClipboardFormatW(SECRET_FORMAT)):
            raise ActionError("O que está copiado foi marcado como secreto (uma senha, por exemplo), então não li.")
        handle = user32.GetClipboardData(UNICODE_TEXT)
        if not handle:
            return ""
        pointer = kernel32.GlobalLock(handle)
        if not pointer:
            return ""
        try:
            return ctypes.wstring_at(pointer).replace("\r\n", "\n")
        finally:
            kernel32.GlobalUnlock(handle)


def copy_text(text: str) -> None:
    raw = text.replace("\n", "\r\n").encode("utf-16-le") + b"\0\0"
    with _Clipboard():
        user32.EmptyClipboard()
        handle = kernel32.GlobalAlloc(0x0002, len(raw))  # GMEM_MOVEABLE
        pointer = kernel32.GlobalLock(handle) if handle else None
        if not pointer:
            raise ActionError("Faltou memória para copiar o texto.")
        ctypes.memmove(pointer, raw, len(raw))
        kernel32.GlobalUnlock(handle)
        if not user32.SetClipboardData(UNICODE_TEXT, handle):  # deu certo: a memória é do Windows
            kernel32.GlobalFree(handle)
            raise ActionError("O Windows não deixou copiar o texto.")


# ------------------------------------------------------------------ o que está aberto

def open_windows() -> list[str]:
    """Títulos das janelas que a pessoa vê, da frente para trás."""
    titles: list[str] = []
    dwm = ctypes.WinDLL("dwmapi")

    @ctypes.WINFUNCTYPE(wintypes.BOOL, wintypes.HWND, wintypes.LPARAM)
    def visit(handle, _):
        if user32.IsWindowVisible(handle):
            cloaked = wintypes.DWORD()  # janelas de apps da loja suspensos
            dwm.DwmGetWindowAttribute(wintypes.HWND(handle), 14, ctypes.byref(cloaked), ctypes.sizeof(cloaked))
            tool = user32.GetWindowLongW(wintypes.HWND(handle), -20) & 0x80  # WS_EX_TOOLWINDOW
            title = window_title(handle).strip()
            if title and title != "Program Manager" and not cloaked.value and not tool:
                titles.append(title)
        return True

    user32.EnumWindows(visit, 0)
    return titles


class _Memory(ctypes.Structure):
    _fields_ = [("length", wintypes.DWORD), ("load", wintypes.DWORD), ("total", ctypes.c_uint64),
                ("free", ctypes.c_uint64), ("rest", ctypes.c_uint64 * 5)]


class _Power(ctypes.Structure):
    _fields_ = [("plugged", ctypes.c_ubyte), ("flag", ctypes.c_ubyte), ("percent", ctypes.c_ubyte),
                ("saver", ctypes.c_ubyte), ("left", wintypes.DWORD), ("full", wintypes.DWORD)]


def system_state() -> str:
    gb = 1024 ** 3
    lines = [f"Hora: {time.strftime('%d/%m/%Y %H:%M')}", f"Windows: {platform.release()} ({platform.version()})"]
    memory = _Memory(length=ctypes.sizeof(_Memory))
    if kernel32.GlobalMemoryStatusEx(ctypes.byref(memory)):
        lines.append(f"Memória: {memory.load}% em uso, {memory.free / gb:.1f} GB livres de {memory.total / gb:.1f} GB")
    drive = os.environ.get("SystemDrive", "C:") + "\\"
    disk = shutil.disk_usage(drive)
    lines.append(f"Disco {drive[:2]} {disk.free / gb:.0f} GB livres de {disk.total / gb:.0f} GB")
    power = _Power()
    if kernel32.GetSystemPowerStatus(ctypes.byref(power)) and power.percent <= 100:
        lines.append(f"Bateria: {power.percent}%, {'na tomada' if power.plugged == 1 else 'fora da tomada'}")
    kernel32.GetTickCount64.restype = ctypes.c_uint64
    minutes = kernel32.GetTickCount64() // 60000
    lines.append(f"Ligado há {minutes // 60} h {minutes % 60} min")
    return "\n".join(lines)


def screen_jpeg(limit: int = MAX_DATA_BYTES) -> bytes:
    from PIL import ImageGrab

    try:
        image = ImageGrab.grab().convert("RGB")
    except OSError as error:  # tela bloqueada ou pedido de administrador
        raise ActionError("O Windows não deixou capturar a tela. Ela está bloqueada?") from error
    image.thumbnail((SCREEN_SIDE, SCREEN_SIDE))
    for quality in (85, 70, 50, 30):
        out = io.BytesIO()
        image.save(out, "JPEG", quality=quality, optimize=True)
        if out.tell() <= limit:
            return out.getvalue()
    raise ActionError("A imagem da tela ficou grande demais.")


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
    def __init__(self, folder: str = "") -> None:
        self.folder = folder  # onde ficam os arquivos vindos da placa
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

    # -------------------------------------------------------- pedidos da IA da placa (tasks.py)
    def screenshot(self) -> tuple[str, bytes]:
        return window_title(user32.GetForegroundWindow()), screen_jpeg()

    def windows(self) -> tuple[str, list[str]]:
        return window_title(user32.GetForegroundWindow()), open_windows()

    def app_names(self) -> list[str]:
        if not self.apps:
            self.refresh()
        return list(self.apps)

    def system(self) -> str:
        return system_state()

    def copied(self) -> str:
        return copied_text()

    def copy(self, text: str) -> None:
        copy_text(text)

    def paste(self, text: str) -> None:
        self.settle()
        copy_text(text)
        time.sleep(0.1)
        press("ctrl", "v")

    def save(self, name: str, text: str) -> str:
        """Sempre um arquivo novo: "notas.txt" vira "notas (2).txt"."""
        try:
            os.makedirs(self.folder, exist_ok=True)
            path = os.path.join(self.folder, rx.unique_name(self.folder, rx.safe_name(name)))
            # O Excel só reconhece os acentos de um CSV com a marca no começo.
            with open(path, "x", encoding="utf-8-sig" if path.lower().endswith(".csv") else "utf-8") as out:
                out.write(text)
        except OSError as error:
            raise ActionError("O Windows não deixou salvar o arquivo.") from error
        return path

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
