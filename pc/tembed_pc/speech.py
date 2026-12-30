"""Reconhecimento de voz no próprio computador, com o Whisper.

A API do Claude não recebe áudio, então a fala vira texto aqui.  O modelo
(`small`, uns 480 MB) é baixado uma vez e depois funciona sem internet; o áudio
nunca sai do computador.
"""

from __future__ import annotations

import wave

MODEL = "small"
RATE = 16000
# Dá ao modelo o vocabulário esperado: nomes em inglês no meio do português.
PROMPT = ("Comandos para o computador: abra o Chrome e pesquise no Google, entre no YouTube, abra o WhatsApp, "
          "o Spotify, a calculadora, aumente o volume, feche a janela.")


class SpeechError(Exception):
    """Mensagem pronta para mostrar na placa e na janela."""


def read_wav(path: str):
    import numpy

    try:
        with wave.open(path, "rb") as source:
            if source.getframerate() != RATE or source.getnchannels() != 1 or source.getsampwidth() != 2:
                raise SpeechError("A gravação chegou em um formato inesperado.")
            data = source.readframes(source.getnframes())
    except (wave.Error, EOFError) as error:
        raise SpeechError("A gravação chegou danificada.") from error
    return numpy.frombuffer(data, dtype="<i2").astype("float32") / 32768.0


class Recognizer:
    def __init__(self, model: str = MODEL, language: str = "pt") -> None:
        self.name = model
        self.language = language
        self.model = None

    def load(self) -> None:
        """Baixa (na primeira vez) e carrega o modelo; demora alguns segundos."""
        from faster_whisper import WhisperModel

        try:
            # Primeiro o que já está no disco, para abrir sem internet.
            self.model = WhisperModel(self.name, device="cpu", compute_type="int8", local_files_only=True)
        except Exception:  # não baixado ainda: huggingface_hub usa vários tipos de erro
            try:
                self.model = WhisperModel(self.name, device="cpu", compute_type="int8")
            except Exception as error:
                raise SpeechError("Não consegui baixar o modelo de voz. Confira a internet do computador.") from error

    def transcribe(self, path: str) -> str:
        if self.model is None:
            raise SpeechError("O reconhecimento de voz ainda está carregando.")
        audio = read_wav(path)
        segments, _ = self.model.transcribe(
            audio, language=self.language, beam_size=5, vad_filter=True, condition_on_previous_text=False,
            initial_prompt=PROMPT if self.language == "pt" else None)
        text = " ".join(segment.text.strip() for segment in segments if segment.no_speech_prob < 0.8)
        return " ".join(text.split())
