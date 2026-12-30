"""Janela do T-Embed PC."""

from __future__ import annotations

import ctypes
import os
import queue
import threading
import time
import tkinter as tk
from tkinter import messagebox, ttk

from .claude import MODELS
from .settings import APP

PAPER, CARD, LINE = "#FAF9F5", "#FFFFFF", "#E8E6DC"
INK, MUTED, ACCENT, GOOD, BAD = "#141413", "#6B6A63", "#C6613F", "#4F7A3A", "#B23B3B"

BOARD = {
    "none": ("Conecte a placa pelo cabo USB", MUTED),
    "console": ("Placa ligada: abra “Voz no PC” nela e clique para ligar ao computador", MUTED),
    "busy": ("Outro programa está usando a porta da placa. Feche o receptor de arquivos.", BAD),
    "connected": ("Placa conectada. Fale com ela.", GOOD),
}


class Window:
    def __init__(self, settings, minimized: bool = False) -> None:
        try:
            ctypes.windll.shcore.SetProcessDpiAwareness(1)  # texto nítido em telas com zoom
        except (AttributeError, OSError):
            pass
        self.settings = settings
        self.on_typed = lambda text: None
        self.events: queue.Queue = queue.Queue()
        self.received = ""
        root = self.root = tk.Tk()
        root.title(APP)
        root.configure(bg=PAPER)
        self.scale = root.winfo_fpixels("1i") / 96
        root.geometry(f"{self.px(560)}x{self.px(600)}")
        root.minsize(self.px(480), self.px(520))
        if minimized:
            root.iconify()
        self._styles()
        self._build()

    def px(self, value: int) -> int:
        return round(value * self.scale)

    def _styles(self) -> None:
        style = ttk.Style(self.root)
        style.theme_use("clam")
        style.configure(".", background=PAPER, foreground=INK, font=("Segoe UI", 10))
        style.configure("TButton", background=CARD, bordercolor=LINE, lightcolor=CARD, darkcolor=CARD, padding=(12, 6),
                        relief="flat")
        style.map("TButton", background=[("active", LINE)])
        style.configure("Accent.TButton", background=ACCENT, foreground="#FFFFFF", bordercolor=ACCENT,
                        lightcolor=ACCENT, darkcolor=ACCENT)
        style.map("Accent.TButton", background=[("active", "#A9502F")])
        style.configure("TEntry", fieldbackground=CARD, bordercolor=LINE, lightcolor=LINE, darkcolor=LINE, padding=6)
        style.configure("TCombobox", fieldbackground=CARD, bordercolor=LINE, lightcolor=LINE, darkcolor=LINE, padding=5)
        style.map("TCombobox", fieldbackground=[("readonly", CARD)])
        style.map("TCheckbutton", background=[("active", PAPER)])

    def _build(self) -> None:
        pad = self.px(20)
        body = tk.Frame(self.root, bg=PAPER)
        body.pack(fill="both", expand=True, padx=pad, pady=pad)

        tk.Label(body, text=APP, bg=PAPER, fg=INK, font=("Georgia", 20)).pack(anchor="w")
        status = tk.Frame(body, bg=PAPER)
        status.pack(anchor="w", pady=(4, 0))
        self.dot = tk.Label(status, text="●", bg=PAPER, fg=MUTED)
        self.dot.pack(side="left")
        self.board = tk.Label(status, bg=PAPER, fg=MUTED, text=BOARD["none"][0])
        self.board.pack(side="left", padx=(4, 0))
        self.voice = tk.Label(body, bg=PAPER, fg=MUTED, text="", anchor="w", justify="left")


        # As configurações ficam embaixo e o histórico ocupa o que sobrar.
        options = tk.Frame(body, bg=PAPER)
        options.pack(side="bottom", fill="x")
        typed = tk.Frame(body, bg=PAPER)
        typed.pack(side="bottom", fill="x", pady=(self.px(10), self.px(16)))
        card = tk.Frame(body, bg=CARD, highlightbackground=LINE, highlightthickness=1)
        card.pack(fill="both", expand=True, pady=(self.px(12), 0))
        self.card = card
        self.history = tk.Text(card, bg=CARD, fg=INK, bd=0, wrap="word", font=("Segoe UI", 10), state="disabled",
                               padx=self.px(14), pady=self.px(12), spacing3=3, height=8, cursor="arrow")
        self.history.pack(fill="both", expand=True)  # rola com a roda do mouse
        for tag, color in (("time", MUTED), ("ok", GOOD), ("bad", BAD)):
            self.history.tag_configure(tag, foreground=color)
        self.history.tag_configure("heard", font=("Segoe UI Semibold", 10))
        for tag in ("ok", "bad"):
            self.history.tag_configure(tag, lmargin1=self.px(44), lmargin2=self.px(44), spacing3=self.px(8))
        self._write([("Os seus pedidos aparecem aqui.", "time")])
        self.empty = True

        tk.Label(typed, text="Escreva um pedido para testar sem a placa", bg=PAPER, fg=INK,
                 font=("Segoe UI Semibold", 10)).pack(anchor="w", pady=(0, 4))

        self.entry = ttk.Entry(typed)
        self.entry.pack(side="left", fill="x", expand=True)
        self.entry.bind("<Return>", lambda event: self._typed())
        ttk.Button(typed, text="Testar pedido", command=self._typed).pack(side="left", padx=(8, 0))

        tk.Label(options, text="Chave da API do Claude, para entender frases livres", bg=PAPER, fg=INK,
                 font=("Segoe UI Semibold", 10)).pack(anchor="w")
        row = tk.Frame(options, bg=PAPER)
        row.pack(fill="x", pady=(4, 0))
        self.key = ttk.Entry(row, show="•")
        self.key.pack(side="left", fill="x", expand=True)
        self.key.bind("<Return>", lambda event: self._save_key())
        ttk.Button(row, text="Salvar chave", style="Accent.TButton", command=self._save_key).pack(side="left",
                                                                                                padx=(8, 0))
        self.key_note = tk.Label(options, bg=PAPER, fg=MUTED, anchor="w")
        self.key_note.pack(fill="x", pady=(2, 8))
        self._show_key()

        row = tk.Frame(options, bg=PAPER)
        row.pack(fill="x")
        names = list(MODELS.values())
        self.model = ttk.Combobox(row, values=names, state="readonly", width=12)
        self.model.set(MODELS[self.settings.model])
        self.model.bind("<<ComboboxSelected>>", self._pick_model)
        self.model.pack(side="left")
        self.auto = tk.BooleanVar(value=self.settings.autostart)
        ttk.Checkbutton(row, text="Abrir com o Windows", variable=self.auto, command=self._pick_auto).pack(
            side="left", padx=(14, 0))
        ttk.Button(row, text="Arquivos recebidos", command=self._open_received).pack(side="right")

    # ------------------------------------------------------------ ações da janela
    def _typed(self) -> None:
        text = self.entry.get().strip()
        if text:
            self.entry.delete(0, "end")
            self.on_typed(text)

    def _save_key(self) -> None:
        value = "".join(self.key.get().split())
        if value and not value.startswith("sk-ant-"):
            messagebox.showwarning(APP, "Essa não parece uma chave do Claude: ela começa com sk-ant-.")
            return
        if not value and not messagebox.askyesno(APP, "Apagar a chave salva?"):
            return
        self.settings.key = value
        self.key.delete(0, "end")
        self._show_key()

    def _show_key(self) -> None:
        key = self.settings.key
        self.key_note.configure(text=f"Chave salva no Windows (termina em {key[-4:]})." if key else
                                "Sem chave, só os pedidos comuns funcionam: abrir, pesquisar, entrar em sites, volume…")

    def _pick_model(self, _event) -> None:
        self.settings.model = next(key for key, name in MODELS.items() if name == self.model.get())
        self.settings.save()
        self.model.selection_clear()

    def _pick_auto(self) -> None:
        self.settings.autostart = self.auto.get()

    def _open_received(self) -> None:
        os.makedirs(self.received, exist_ok=True)
        os.startfile(self.received)

    # ------------------------------------------------------------ avisos das outras threads
    def notify(self, kind: str, **data) -> None:
        self.events.put((kind, data))

    def ask(self, question: str) -> bool:
        """Chamado pela thread de trabalho: pergunta na janela e espera."""
        done, answer = threading.Event(), []
        self.events.put(("ask", {"question": question, "done": done, "answer": answer}))
        done.wait()
        return answer[0]

    def _pump(self) -> None:
        while True:
            try:
                kind, data = self.events.get_nowait()
            except queue.Empty:
                break
            getattr(self, "_on_" + kind)(**data)
        self.root.after(80, self._pump)

    def _on_board(self, state: str) -> None:
        text, color = BOARD[state]
        self.board.configure(text=text, fg=INK if state == "connected" else color)
        self.dot.configure(fg=color)

    def _on_status(self, text: str, bad: bool = False) -> None:
        self.voice.configure(text=text, fg=BAD if bad else MUTED)
        if text:
            self.voice.pack(fill="x", before=self.card)
        else:
            self.voice.pack_forget()

    def _on_heard(self, text: str) -> None:
        self._write([(time.strftime("%H:%M  "), "time"), (f"“{text}”\n", "heard")])

    def _on_result(self, heard: str, detail: str, ok: bool) -> None:
        self._write([(detail + "\n", "ok" if ok else "bad")])

    def _on_file(self, path: str) -> None:
        self._write([(time.strftime("%H:%M  "), "time"), (f"Arquivo recebido: {os.path.basename(path)}\n", "ok")])

    def _on_ask(self, question: str, done, answer: list) -> None:
        answer.append(messagebox.askyesno(APP, f"Posso fazer isto?\n\n{question}", default="no"))
        done.set()

    empty = False

    def _write(self, parts) -> None:
        self.history.configure(state="normal")
        if self.empty:
            self.history.delete("1.0", "end")
            self.empty = False
        for text, tag in parts:
            self.history.insert("end", text, tag)
        self.history.configure(state="disabled")
        self.history.see("end")

    def run(self, received: str) -> None:
        self.received = received
        self._pump()
        self.root.mainloop()
