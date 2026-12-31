"""Peças falsas para testar o T-Embed PC sem Windows, microfone ou internet."""

import os
import sys

ROOT = os.path.dirname(os.path.dirname(os.path.dirname(os.path.abspath(__file__))))
sys.path.insert(0, os.path.join(ROOT, "pc"))
sys.path.insert(0, os.path.join(ROOT, "tools"))

from tembed_pc import phrases  # noqa: E402

APPS = {"chrome": "Google Chrome", "google chrome": "Google Chrome", "calculadora": "Calculadora",
        "bloco de notas": "Bloco de Notas", "word": "Word"}


def find_app(name):
    return APPS.get(phrases.fold(name), "")


class FakeRecognizer:
    """"Reconhece" o texto guardado no próprio arquivo de áudio."""

    def __init__(self, delay=0.0):
        self.delay = delay
        self.seen = []

    def load(self):
        pass

    def transcribe(self, path):
        import time

        time.sleep(self.delay)
        self.seen.append(path)
        with open(path, "rb") as handle:
            return handle.read().split(b"\0")[0].decode("utf-8")


class FakeComputer:
    def __init__(self):
        self.done = []
        self.clipboard = "o que a pessoa copiou"
        self.pasted = []
        self.saved = {}
        self.image = b"\xff\xd8" + bytes(range(256)) * 300 + b"\xff\xd9"

    find_app = staticmethod(find_app)

    def start(self):
        pass

    def run(self, action):
        self.done.append(action)

    def screenshot(self):
        return "Planilha – Excel", self.image

    def windows(self):
        return "Planilha – Excel", ["Planilha – Excel", "YouTube – Google Chrome"]

    def app_names(self):
        return ["Word", "Calculadora"]

    def system(self):
        return "Memória: 40% em uso"

    def copied(self):
        return self.clipboard

    def copy(self, text):
        self.clipboard = text

    def paste(self, text):
        self.pasted.append(text)

    def save(self, name, text):
        self.saved[name] = text
        return "/recebidos/" + name
