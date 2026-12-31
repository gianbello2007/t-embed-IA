"""Do áudio à ação: reconhece a fala, monta o plano, confirma e executa."""

from __future__ import annotations

import logging
import os
import queue
import threading
import time
from dataclasses import dataclass, field

from . import link as wire
from . import phrases, tasks
from .actions import InvalidAction

log = logging.getLogger("tembed_pc")

CONFIRM_LIMIT = 60.0
TASK_CONFIRM_LIMIT = 125.0  # a placa desiste antes, em 2 minutos


class Problem(Exception):
    """Mensagem pronta para mostrar na placa e na janela."""


@dataclass
class Command:
    id: int
    path: str = ""                 # WAV da placa; vazio quando veio digitado
    text: str = ""
    task: bool = False             # pedido da IA da placa; path é o JSON
    deliver: object = None         # (tipo, dados)
    report: object = None          # (stage, heard, detail, step, total)
    cancelled: threading.Event = field(default_factory=threading.Event)
    answered: threading.Event = field(default_factory=threading.Event)


class Assistant:
    """`recognizer.transcribe(caminho)`, `computer` (start, find_app, run) e
    `planner()` (devolve um objeto com plan(texto), ou None sem chave) são
    passados de fora."""

    def __init__(self, recognizer, computer, planner, known_errors=(), notify=lambda kind, **data: None) -> None:
        self.recognizer = recognizer
        self.computer = computer
        self.planner = planner
        self.known_errors = (Problem, *known_errors)
        self.notify = notify
        self.link = None
        self.ready = threading.Event()  # modelo de voz carregado
        self.load_error = ""
        self._queue: queue.Queue[Command | None] = queue.Queue()
        self._commands: dict[int, Command] = {}  # na fila ou em execução
        self._lock = threading.Lock()

    # ------------------------------------------------------------ entradas
    def voice(self, voice_id: int, path: str) -> None:
        def report(stage, heard="", detail="", step=0, total=0):
            if self.link is not None:
                self.link.report(voice_id, stage, heard, detail, step, total)
        self._submit(Command(voice_id, path=path, report=report))

    def task(self, task_id: int, path: str) -> None:
        def report(stage, heard="", detail="", step=0, total=0):
            if self.link is not None:
                self.link.report(task_id, stage, heard, detail, step, total)

        def deliver(kind, data):
            if self.link is not None:
                self.link.deliver(task_id, kind, data)
        self._submit(Command(task_id, path=path, task=True, report=report, deliver=deliver))

    def typed(self, text: str) -> None:
        """Um pedido escrito na janela, para testar sem a placa."""
        self._submit(Command(0, text=text, report=lambda *args, **kwargs: None))

    def reply(self, command_id: int, accept: bool) -> None:
        with self._lock:
            command = self._commands.get(command_id)
        if command is None:
            return
        if not accept:
            command.cancelled.set()
            if self.link is not None:
                self.link.drop(command_id)
        command.answered.set()

    def _submit(self, command: Command) -> None:
        with self._lock:
            for previous in self._commands.values():  # a placa já desistiu deles
                previous.cancelled.set()
                previous.answered.set()
            self._commands[command.id] = command
        command.report(wire.THINKING if command.task else wire.TRANSCRIBING)
        self._queue.put(command)

    # ------------------------------------------------------------ execução
    def load(self) -> None:
        self.notify("status", text="Preparando o reconhecimento de voz (na primeira vez baixa uns 480 MB)…")
        try:
            self.recognizer.load()
        except Exception as error:
            log.exception("modelo de voz")
            self.load_error = str(error) if isinstance(error, self.known_errors) else \
                "O reconhecimento de voz não carregou."
            self.notify("status", text=self.load_error, bad=True)
            return
        self.load_error = ""
        self.ready.set()
        self.notify("status", text="")

    def work(self) -> None:
        """Laço da thread de trabalho."""
        while True:
            command = self._queue.get()
            if command is None:
                return
            try:
                if command.task:
                    self._run_task(command)
                else:
                    self._run(command)
            finally:
                with self._lock:
                    if self._commands.get(command.id) is command:
                        del self._commands[command.id]
                if command.path:
                    try:
                        os.remove(command.path)  # a gravação não fica no computador
                    except OSError:
                        pass

    def stop(self) -> None:
        self._queue.put(None)

    def _run(self, command: Command) -> None:
        heard = command.text
        try:
            self._check(command)
            if command.path:
                heard = self._listen(command)
            self.notify("heard", text=heard)
            command.report(wire.THINKING, heard)
            plan = self._plan(heard)
            self._check(command)
            if not plan.actions:
                self._finish(command, wire.DONE, heard, plan.message or "Não há nada a fazer com esse pedido.")
                return
            if any(action.needs_confirmation for action in plan.actions):
                self._confirm(command, heard, plan)
            self.computer.start()
            for index, action in enumerate(plan.actions, 1):
                self._check(command)
                command.report(wire.RUNNING, heard, action.label, index, len(plan.actions))
                self.computer.run(action)
            self._finish(command, wire.DONE, heard, "; ".join(action.label for action in plan.actions))
        except _Cancelled:
            self._finish(command, wire.CANCELLED, heard, "Cancelado.")
        except self.known_errors as error:
            self._finish(command, wire.FAILED, heard, str(error))
        except Exception:
            log.exception("pedido")
            self._finish(command, wire.FAILED, heard, "Algo deu errado no computador. Veja o registro do T-Embed PC.")

    def _run_task(self, command: Command) -> None:
        label = "Pedido da IA da placa"
        try:
            self._check(command)
            with open(command.path, "rb") as handle:
                task = tasks.read(handle.read())
            label = task.label
            self.notify("heard", text=f"IA da placa: {label}")
            if task.question:
                command.answered.clear()
                command.deliver(wire.TEXT, tasks.cut(task.question, tasks.MAX_WRITTEN * 4).encode("utf-8"))
                command.report(wire.CONFIRM, "", label)
                if not command.answered.wait(TASK_CONFIRM_LIMIT):
                    raise _Cancelled
                self._check(command)

            def step(what, index, total):
                self._check(command)
                command.report(wire.RUNNING, "", what, index, total)
            command.report(wire.RUNNING, "", label, 1, 1)
            answer = task.run(self.computer, step)
            self._check(command)
            if answer.image:
                command.deliver(wire.JPEG, answer.image)
                self._finish(command, wire.DONE, label, answer.text)
                return
            command.deliver(wire.TEXT, answer.text.encode("utf-8"))
            self._finish(command, wire.DONE, label, answer.detail)
        except _Cancelled:
            self._finish(command, wire.CANCELLED, label, "Cancelado.")
        except InvalidAction as error:
            self._finish(command, wire.FAILED, label, f"Pedido recusado: {error}.")
        except self.known_errors as error:
            self._finish(command, wire.FAILED, label, str(error))
        except Exception:
            log.exception("pedido da placa")
            self._finish(command, wire.FAILED, label, "Algo deu errado no computador. Veja o registro do T-Embed PC.")

    def _finish(self, command: Command, stage: int, heard: str, detail: str) -> None:
        command.report(stage, heard, detail)
        self.notify("result", heard=heard, detail=detail, ok=stage == wire.DONE)

    @staticmethod
    def _check(command: Command) -> None:
        if command.cancelled.is_set():
            raise _Cancelled

    def _listen(self, command: Command) -> str:
        if not self.ready.is_set():
            command.report(wire.TRANSCRIBING, detail="Preparando o reconhecimento de voz…")
        while not self.ready.wait(0.2):
            self._check(command)
            if self.load_error:
                raise Problem(self.load_error)
        started = time.monotonic()
        text = self.recognizer.transcribe(command.path)
        log.info("fala reconhecida em %.1f s", time.monotonic() - started)
        self._check(command)
        if not text:
            raise Problem("Não ouvi nenhuma fala. Fale mais perto da placa.")
        return text

    def _plan(self, heard: str):
        plan = phrases.understand(heard, self.computer.find_app)
        if plan is not None and plan.certain:
            return plan
        claude = self.planner()
        if claude is not None:
            return claude.plan(heard)
        if plan is not None:
            return plan
        raise Problem("Não entendi esse pedido. Com a chave do Claude no T-Embed PC eu entendo frases livres.")

    def _confirm(self, command: Command, heard: str, plan) -> None:
        question = "; ".join(action.label for action in plan.actions)
        command.answered.clear()
        command.report(wire.CONFIRM, heard, question)
        if command.path:
            answered = command.answered.wait(CONFIRM_LIMIT)
        else:
            answered = self.ask(question)
        self._check(command)
        if not answered:
            raise _Cancelled

    def ask(self, question: str) -> bool:
        """Confirmação de um pedido digitado; a janela substitui."""
        return False


class _Cancelled(Exception):
    pass


# ---------------------------------------------------------------- conexão

def serve(assistant: Assistant, folder: str, voice_folder: str, stop: threading.Event,
          notify=lambda kind, **data: None) -> None:
    """Procura a placa, conversa com ela e volta a procurar quando some."""
    rx = wire.rx
    told = None
    while not stop.is_set():
        usb_mode, console = rx.find_ports()
        state = "found" if usb_mode else "console" if console else "none"
        if state != told and state != "found":
            told = state
            notify("board", state=state)
        if not usb_mode:
            stop.wait(1.0)
            continue
        try:
            transport = rx.SerialTransport(usb_mode[0].device)
        except Exception:  # outro programa está com a porta aberta
            if told != "busy":
                told = "busy"
                notify("board", state="busy")
            stop.wait(1.5)
            continue
        link = wire.Link(transport, folder, voice_folder, assistant.voice, assistant.reply,
                         on_file=lambda path: notify("file", path=path), on_task=assistant.task, log=log.info)
        assistant.link = link
        try:
            while not stop.is_set():
                link.step()
                if link.connected and told != "connected":
                    told = "connected"
                    notify("board", state="connected")
        except Exception as error:  # cabo puxado ou placa reiniciada
            log.info("conexão perdida: %s", error)
        finally:
            assistant.link = None
            if link.transfer is not None:
                link.transfer.discard()
            transport.close()
        stop.wait(0.5)
