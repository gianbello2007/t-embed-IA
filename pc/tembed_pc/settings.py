"""Preferências, chave do Claude e início junto com o Windows."""

from __future__ import annotations

import json
import os
import sys
import winreg

import keyring
import keyring.errors

from .claude import DEFAULT_MODEL, MODELS

APP = "T-Embed PC"
LAUNCHER = os.path.join(os.path.dirname(os.path.dirname(os.path.abspath(__file__))), "iniciar.pyw")
RUN_KEY = r"Software\Microsoft\Windows\CurrentVersion\Run"
DATA = os.path.join(os.environ.get("LOCALAPPDATA", os.path.expanduser("~")), APP, "dados")
FILE = os.path.join(DATA, "ajustes.json")


class Settings:
    def __init__(self) -> None:
        os.makedirs(DATA, exist_ok=True)
        try:
            with open(FILE, encoding="utf-8") as handle:
                stored = json.load(handle)
        except (OSError, ValueError):
            stored = {}
        model = stored.get("modelo") if isinstance(stored, dict) else None
        self.model = model if model in MODELS else DEFAULT_MODEL

    def save(self) -> None:
        with open(FILE, "w", encoding="utf-8") as handle:
            json.dump({"modelo": self.model}, handle, ensure_ascii=False, indent=2)

    # A chave fica no Gerenciador de Credenciais do Windows, nunca em arquivo.
    @property
    def key(self) -> str:
        return keyring.get_password(APP, "claude") or os.environ.get("ANTHROPIC_API_KEY", "")

    @key.setter
    def key(self, value: str) -> None:
        if value:
            keyring.set_password(APP, "claude", value)
            return
        try:
            keyring.delete_password(APP, "claude")
        except keyring.errors.PasswordDeleteError:
            pass

    @property
    def autostart(self) -> bool:
        try:
            with winreg.OpenKey(winreg.HKEY_CURRENT_USER, RUN_KEY) as key:
                winreg.QueryValueEx(key, APP)
            return True
        except OSError:
            return False

    @autostart.setter
    def autostart(self, on: bool) -> None:
        with winreg.OpenKey(winreg.HKEY_CURRENT_USER, RUN_KEY, 0, winreg.KEY_SET_VALUE) as key:
            if on:
                python = os.path.join(os.path.dirname(sys.executable), "pythonw.exe")
                winreg.SetValueEx(key, APP, 0, winreg.REG_SZ, f'"{python}" "{LAUNCHER}" --minimizado')
                return
            try:
                winreg.DeleteValue(key, APP)
            except OSError:
                pass
