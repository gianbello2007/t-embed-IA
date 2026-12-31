#!/usr/bin/env python3
"""Pedidos da IA da placa de ponta a ponta: o código da placa (cdc_sim) contra
o T-Embed PC de verdade, com um computador falso.

Uso: python3 tests/pc/test_task.py <caminho do cdc_sim>
"""

import json
import os
import subprocess
import sys
import tempfile
import threading
import time
import zlib

from fakes import ROOT, FakeComputer

sys.path.insert(0, os.path.join(ROOT, "tests", "host"))
from test_transfer import PipeTransport  # noqa: E402

from tembed_pc import link as wire  # noqa: E402
from tembed_pc import tasks  # noqa: E402
from tembed_pc.actions import ActionError, InvalidAction  # noqa: E402
from tembed_pc.assistant import Assistant  # noqa: E402

ACT = "agir_no_computador"
WRITE = "escrever_no_computador"
LOOK = "consultar_computador"
SEE = "ver_tela_do_computador"


def ask(sim, tmp, tool, data, answer="yes", *flags, computer=None):
    """Devolve (estados na placa, dados recebidos por ela, computador)."""
    source = os.path.join(tmp, "pedido.json")
    with open(source, "w", encoding="utf-8") as handle:
        json.dump({"tool": tool, "input": data}, handle, ensure_ascii=False)
    pending, received = os.path.join(tmp, "pedidos"), os.path.join(tmp, "recebidos")
    computer = computer or FakeComputer()
    assistant = Assistant(None, computer, lambda: None, (ActionError,))
    worker = threading.Thread(target=assistant.work, daemon=True)
    worker.start()
    process = subprocess.Popen([sim, "--timeout", "300", "--task", "--voice", answer, *flags, source],
                               stdin=subprocess.PIPE, stdout=subprocess.PIPE, stderr=subprocess.PIPE)
    link = wire.Link(PipeTransport(process), received, pending, assistant.voice, assistant.reply,
                     on_task=assistant.task)
    assistant.link = link
    deadline = time.monotonic() + 60
    while not (process.poll() is not None and link.transport.eof):
        assert time.monotonic() < deadline, "o simulador não terminou"
        link.step(0.01)
    process.stdin.close()
    assistant.stop()
    worker.join(10)
    lines = process.stderr.read().decode("utf-8").splitlines()
    assert process.returncode == 0, lines
    states = [line.split("\t")[1:] for line in lines if line.startswith("VOICE\t")]
    blobs = []
    for number, line in enumerate((line for line in lines if line.startswith("DATA\t")), 1):
        _, kind, size, crc = line.split("\t")
        with open(f"{source}.{number}", "rb") as handle:
            blob = handle.read()
        os.remove(f"{source}.{number}")
        assert (len(blob), zlib.crc32(blob)) == (int(size), int(crc, 16))
        blobs.append((int(kind), blob))
    assert os.listdir(received) == [] and os.listdir(pending) == [], "o pedido não fica no computador"
    return states, blobs, computer


def test_act(sim, tmp):
    acoes = [{"tipo": "abrir_app", "alvo": "Chrome"}, {"tipo": "pesquisar", "texto": "receita de pão"},
             {"tipo": "volume", "alvo": "definir", "quantidade": 30}]
    states, blobs, computer = ask(sim, tmp, ACT, {"acoes": acoes})
    assert [action.label for action in computer.done] == ["Pesquisar “receita de pão” no Google no Chrome",
                                                          "Volume em 30%"], computer.done
    assert states[-1][0] == "5" and "3" not in [state[0] for state in states], states
    assert blobs == [(0, "Feito no computador: Pesquisar “receita de pão” no Google no Chrome; Volume em 30%".encode())]


def test_confirmation(sim, tmp):
    long = "palavra " * 60  # não cabe num estado, então a pergunta inteira vai nos dados
    acoes = [{"tipo": "digitar", "texto": long}, {"tipo": "energia", "alvo": "desligar"}]
    states, blobs, computer = ask(sim, tmp, ACT, {"acoes": acoes})
    assert len(computer.done) == 2 and "3" in [state[0] for state in states], states
    question = blobs[0][1].decode()
    assert long.strip() in question and "2. Desligar o computador em 30 segundos" in question, question
    states, _, computer = ask(sim, tmp, ACT, {"acoes": acoes}, "no")
    assert computer.done == [] and states[-1][0] == "7", states


def test_asks_first(sim, tmp):
    def question(*acoes):
        return tasks.read(json.dumps({"tool": ACT, "input": {"acoes": acoes}}).encode()).question

    site = {"tipo": "abrir_site", "alvo": "https://www.exemplo.com/receitas"}
    assert question(site, {"tipo": "atalho", "alvo": "copiar"}) == ""
    for extra in ("?q=segredo", "#segredo", "/" + "a" * 100):
        address = site["alvo"] + extra
        assert question({**site, "alvo": address}) == f"1. Abrir {address}", "o endereço aparece inteiro"
    # copiar e depois colar não escapa da pergunta do modo "colar"
    assert question({"tipo": "atalho", "alvo": "colar"}) and question({"tipo": "atalho", "alvo": "enter"})


def test_screen(sim, tmp):
    computer = FakeComputer()
    computer.image = os.urandom(300_000)
    started = time.monotonic()
    states, blobs, _ = ask(sim, tmp, SEE, {}, computer=computer)
    print(f"  imagem de 300 KB em {time.monotonic() - started:.1f} s")
    assert blobs[-1] == (1, computer.image) and len(blobs) == 2
    assert "Planilha" in states[-1][3], states
    states, blobs, _ = ask(sim, tmp, SEE, {}, "no")
    assert len(blobs) == 1 and states[-1][0] == "7", "sem o Fazer a imagem não sai do computador"


def test_noise(sim, tmp):
    computer = FakeComputer()
    computer.image = os.urandom(6_000)
    states, blobs, _ = ask(sim, tmp, SEE, {}, "yes", "--drop-out", "5", "--corrupt-out", "7", "--corrupt-in", "2503",
                           computer=computer)
    assert blobs[-1] == (1, computer.image) and states[-1][0] == "5", states


def test_write(sim, tmp):
    text = "Olá, João!\n\tação “certa” 😀\n" * 300
    states, blobs, computer = ask(sim, tmp, WRITE, {"texto": text, "modo": "colar"})
    assert computer.pasted == [text] and blobs[0] == (0, text.encode()), states
    states, _, computer = ask(sim, tmp, WRITE, {"texto": "a\x1b[2J\x07b\r\n", "modo": "copiar"})
    assert computer.clipboard == "a[2Jb\n" and "3" not in [state[0] for state in states], computer.clipboard
    states, blobs, computer = ask(sim, tmp, WRITE, {"texto": "a;b\n1;2", "modo": "arquivo", "nome": "gastos.csv"})
    assert computer.saved == {"gastos.csv": "a;b\n1;2"} and b"gastos.csv" in blobs[-1][1], states


def test_look(sim, tmp):
    _, blobs, _ = ask(sim, tmp, LOOK, {"o_que": "janelas"})
    assert "YouTube" in blobs[0][1].decode()
    states, blobs, _ = ask(sim, tmp, LOOK, {"o_que": "texto_copiado"})
    assert "3" in [state[0] for state in states] and "o que a pessoa copiou" in blobs[-1][1].decode()
    computer = FakeComputer()
    computer.clipboard = ""
    states, _, _ = ask(sim, tmp, LOOK, {"o_que": "texto_copiado"}, computer=computer)
    assert states[-1][0] == "6" and "copiado" in states[-1][3], states


def test_partial(sim, tmp):
    class Broken(FakeComputer):
        def run(self, action):
            if action.type == "abrir_pasta":
                raise ActionError("O Windows não conseguiu.")
            super().run(action)

    acoes = [{"tipo": "abrir_app", "alvo": "Word"}, {"tipo": "abrir_pasta", "alvo": "downloads"}]
    states, _, _ = ask(sim, tmp, ACT, {"acoes": acoes}, computer=Broken())
    assert states[-1][0] == "6" and "feito: Abrir Word" in states[-1][3], states


def test_refused(sim, tmp):
    states, _, _ = ask(sim, tmp, "rodar_comando", {"comando": "format c:"})
    assert states[-1][0] == "6" and "atualize" in states[-1][3], states
    bad = [
        (ACT, {}), (ACT, {"acoes": []}), (ACT, {"acoes": ["abrir"]}), (ACT, {"acoes": [{}]}),
        (ACT, {"acoes": [{"tipo": "executar", "alvo": "cmd"}]}), (ACT, {"acoes": [{"tipo": "abrir_app", "x": 1}]}),
        (ACT, {"acoes": [{"tipo": "abrir_site", "alvo": "file:///c:/x.exe"}]}),
        (ACT, {"acoes": [{"tipo": "abrir_app", "alvo": ["a"]}]}),
        (ACT, {"acoes": [{"tipo": "volume", "alvo": "definir", "quantidade": "30"}]}),
        (ACT, {"acoes": [{"tipo": "abrir_app", "alvo": "Word"}] * 9}),
        (LOOK, {"o_que": "senhas"}), (LOOK, {}), (WRITE, {"texto": " \n"}), (WRITE, {"texto": 3}),
        (WRITE, {"texto": "x", "modo": "executar"}), (WRITE, {"texto": "x" * 70_000}),
        *[(WRITE, {"texto": "x", "modo": "arquivo", "nome": name})
          for name in ("", "x", "x.bat", "x.txt.exe", "x.lnk", "x.js", "x.py", ".txt", "x.txt:oculto", "x.ps1", "x.hta")],
    ]
    for tool, data in bad:
        try:
            tasks.read(json.dumps({"tool": tool, "input": data}).encode())
        except InvalidAction:
            continue
        raise AssertionError((tool, data))
    for raw in (b"", b"[]", b"{", b'{"tool": 1, "input": {}}', b'{"tool": "' + ACT.encode() + b'", "input": []}',
                b"\xff\xfe", b"[" * 100_000):
        try:
            tasks.read(raw)
        except InvalidAction:
            continue
        raise AssertionError(raw[:40])
    name = tasks.file_name("..\\..\\Windows/notas.txt")
    assert name == "notas.txt", name


def main():
    sim = sys.argv[1]
    for test in (test_act, test_confirmation, test_asks_first, test_screen, test_noise, test_write, test_look, test_partial,
                 test_refused):
        with tempfile.TemporaryDirectory() as tmp:
            test(sim, tmp)
    print("AI requests on the computer OK")


if __name__ == "__main__":
    main()
