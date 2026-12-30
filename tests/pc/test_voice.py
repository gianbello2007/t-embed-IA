#!/usr/bin/env python3
"""Comando de voz de ponta a ponta: o código da placa (cdc_sim) contra o
T-Embed PC de verdade, com reconhecimento de voz e computador falsos.

Uso: python3 tests/pc/test_voice.py <caminho do cdc_sim>
"""

import os
import subprocess
import sys
import tempfile
import threading
import time

from fakes import ROOT, FakeComputer, FakeRecognizer

sys.path.insert(0, os.path.join(ROOT, "tests", "host"))
from test_transfer import PipeTransport  # noqa: E402

from tembed_pc import link as wire  # noqa: E402
from tembed_pc.assistant import Assistant  # noqa: E402

LONG = "pesquise " + "ação " * 100


def speak(sim, tmp, phrase, answer="yes", *flags, delay=0.0):
    """Devolve (estados vistos na placa, ações executadas, arquivos que sobraram)."""
    source = os.path.join(tmp, "comando.wav")
    with open(source, "wb") as handle:
        handle.write(phrase.encode("utf-8") + b"\0" * 60_000)
    voices, received = os.path.join(tmp, "voz"), os.path.join(tmp, "recebidos")
    computer = FakeComputer()
    assistant = Assistant(FakeRecognizer(delay), computer, planner=lambda: None)
    assistant.ready.set()
    worker = threading.Thread(target=assistant.work, daemon=True)
    worker.start()
    process = subprocess.Popen([sim, "--timeout", "300", "--voice", answer, *flags, source], stdin=subprocess.PIPE,
                               stdout=subprocess.PIPE, stderr=subprocess.PIPE)
    link = wire.Link(PipeTransport(process), received, voices, assistant.voice, assistant.reply)
    assistant.link = link
    deadline = time.monotonic() + 60
    while not (process.poll() is not None and link.transport.eof):
        assert time.monotonic() < deadline, "o simulador não terminou"
        link.step(0.02)
    process.stdin.close()
    assistant.stop()
    worker.join(10)
    lines = process.stderr.read().decode("utf-8").splitlines()
    states = [line.split("\t")[1:] for line in lines if line.startswith("VOICE\t")]
    assert process.returncode == 0, lines
    assert os.listdir(received) == [], "a gravação não pode ir para os arquivos recebidos"
    return states, [action.label for action in computer.done], os.listdir(voices)


def test_runs(sim, tmp):
    states, done, left = speak(sim, tmp, "Abra a calculadora e entre no YouTube")
    assert done == ["Abrir Calculadora", "Entrar em www.youtube.com"], done
    assert states[-1] == ["5", "0/0", "Abra a calculadora e entre no YouTube",
                          "Abrir Calculadora; Entrar em www.youtube.com"], states
    assert left == [], "a gravação deve ser apagada"


def test_noise(sim, tmp):
    states, done, _ = speak(sim, tmp, "Abra a calculadora", "yes", "--drop-out", "5", "--corrupt-out", "7",
                            "--corrupt-in", "301")
    assert done == ["Abrir Calculadora"], done  # uma vez só, mesmo com repetições
    assert states[-1][0] == "5", states


def test_confirmation(sim, tmp):
    states, done, _ = speak(sim, tmp, "Desligue o computador", "yes")
    assert "3" in [state[0] for state in states], states
    assert done == ["Desligar o computador em 30 segundos"], done
    states, done, _ = speak(sim, tmp, "Desligue o computador", "no")
    assert done == [] and states[-1][0] == "7", (states, done)


def test_cancel(sim, tmp):
    states, done, _ = speak(sim, tmp, "Abra a calculadora", "cancel", delay=1.0)
    assert done == [] and states[-1][0] == "7", (states, done)


def test_not_understood(sim, tmp):
    states, done, _ = speak(sim, tmp, "Quanto é dois mais dois?")
    assert done == [] and states[-1][0] == "6", states
    states, done, _ = speak(sim, tmp, "")
    assert done == [] and "fala" in states[-1][3], states


def test_long_text(sim, tmp):
    states, done, _ = speak(sim, tmp, LONG)
    assert len(done) == 1
    for state in states:
        for text in state[2:]:
            assert len(text.encode("utf-8")) <= wire.MAX_TEXT_BYTES and "\ufffd" not in text, state
    assert states[-1][2].endswith("…"), states[-1]


def main():
    sim = sys.argv[1]
    for test in (test_runs, test_noise, test_confirmation, test_cancel, test_not_understood, test_long_text):
        with tempfile.TemporaryDirectory() as tmp:
            test(sim, tmp)
    print("voice command tests OK")


if __name__ == "__main__":
    main()
