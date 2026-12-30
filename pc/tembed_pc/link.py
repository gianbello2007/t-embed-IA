"""Conversa com a placa pelo cabo USB.

Usa o mesmo protocolo do receptor de arquivos (tembed_receiver.py), então
também recebe os arquivos enviados pela placa.  Os comandos de voz chegam como
um envio especial (VOICE_OFFER); a partir daí o programa informa em que pé está
com VOICE_STATE, e a placa confirma, responde ou cancela.
"""

from __future__ import annotations

import os
import struct
import sys
import threading
import time

try:
    import tembed_receiver as rx
except ImportError:  # rodando de dentro do repositório
    sys.path.insert(0, os.path.join(os.path.dirname(os.path.abspath(__file__)), "..", "..", "tools"))
    import tembed_receiver as rx

VOICE_OFFER, VOICE_STATE, VOICE_ACK, VOICE_REPLY = 0x13, 0x50, 0x51, 0x52

TRANSCRIBING, THINKING, CONFIRM, RUNNING, DONE, FAILED, CANCELLED = range(1, 8)
FINAL = (DONE, FAILED, CANCELLED)

MAX_VOICE_BYTES = 2 * 1024 * 1024
MAX_TEXT_BYTES = 240  # cada texto na placa (voice::Status)
RESEND = 0.5          # sem confirmação da placa
HEARTBEAT = 2.0       # confirmado: só mostra que o programa continua vivo
GIVE_UP = 15.0        # estado final que ninguém confirma


def cut(text: str, limit: int = MAX_TEXT_BYTES) -> bytes:
    raw = text.encode("utf-8")
    if len(raw) <= limit:
        return raw
    return raw[:limit - 3].decode("utf-8", "ignore").rstrip().encode("utf-8") + "…".encode("utf-8")


class Link(rx.Receiver):
    HELLO_NAME = b"TEMBED-PC"

    def __init__(self, transport, folder: str, voice_folder: str, on_voice, on_reply, on_file=lambda path: None,
                 log=lambda text: None) -> None:
        super().__init__(transport, folder, log=log, progress=False)
        self.voice_folder = voice_folder
        self.on_voice = on_voice  # (id, caminho do WAV)
        self.on_reply = on_reply  # (id, aceitou)
        self.on_file = on_file    # (caminho)
        self.voice_id: int | None = None
        self._lock = threading.Lock()
        self._state = None        # (seq, dados, final)
        self._seq = 0
        self._sent = 0.0
        self._first = 0.0
        self._acked = False
        os.makedirs(voice_folder, exist_ok=True)

    def report(self, voice_id: int, stage: int, heard: str = "", detail: str = "", step: int = 0,
               total: int = 0) -> None:
        """Pode ser chamado de outra thread; vale sempre o último estado."""
        said = cut(heard)
        payload = struct.pack("<IBBBH", voice_id, stage, step, total, len(said)) + said + cut(detail)
        with self._lock:
            self._seq += 1
            self._state = (self._seq, payload, stage in FINAL)
            self._acked = False
            self._sent = 0.0
            self._first = time.monotonic()

    def step(self, timeout: float = 0.05) -> None:
        super().step(timeout)
        now = time.monotonic()
        with self._lock:
            if self._state is None:
                return
            seq, payload, final = self._state
            if final and (self._acked or now - self._first > GIVE_UP):
                self._state = None
                return
            if now - self._sent < (HEARTBEAT if self._acked else RESEND):
                return
            self._sent = now
        self.send(VOICE_STATE, seq, payload)

    def handle(self, frame_type: int, seq: int, payload: bytes) -> None:
        if frame_type == VOICE_OFFER and len(payload) >= 11:
            voice_id, size = struct.unpack_from("<II", payload)
            if size > MAX_VOICE_BYTES:
                self.send(rx.REJECT, 0, self.id_payload(voice_id, "gravação grande demais".encode()))
                return
            self.voice_id = voice_id
            self.on_offer(payload, self.voice_folder)
        elif frame_type == VOICE_ACK:
            with self._lock:
                if self._state is not None and self._state[0] == seq:
                    self._acked = True
        elif frame_type == VOICE_REPLY and len(payload) >= 5:
            self.on_reply(struct.unpack_from("<I", payload)[0], payload[4] == 1)
        else:
            super().handle(frame_type, seq, payload)

    def completed(self, t) -> None:
        if t.id == self.voice_id:
            self.on_voice(t.id, t.path)
        else:
            self.on_file(t.path)
