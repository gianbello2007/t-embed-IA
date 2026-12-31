from __future__ import annotations

import argparse
import ctypes
import logging
import logging.handlers
import os
import sys
import tempfile
import threading

from . import __version__


def main(argv=None) -> int:
    parser = argparse.ArgumentParser(prog="tembed_pc", description="Executa no PC os comandos falados no T-Embed AI.")
    parser.add_argument("--minimizado", action="store_true", help="abre a janela minimizada")
    parser.add_argument("--baixar-voz", action="store_true", help="só baixa o modelo de voz e sai (instalador)")
    parser.add_argument("--version", action="version", version=__version__)
    args = parser.parse_args(argv)

    from .speech import Recognizer, SpeechError

    recognizer = Recognizer()
    if args.baixar_voz:
        try:
            recognizer.load()
        except SpeechError as error:
            print(error)
            return 1
        return 0

    from . import assistant as core
    from .claude import Claude, ClaudeError
    from .settings import APP, DATA, Settings
    from .window import Window
    from .windows import ActionError, Computer

    # Uma cópia só: a porta da placa aceita um programa de cada vez.
    kernel32 = ctypes.WinDLL("kernel32", use_last_error=True)
    mutex = kernel32.CreateMutexW(None, False, "TEmbedPC")
    if mutex and ctypes.get_last_error() == 183:  # ERROR_ALREADY_EXISTS
        ctypes.windll.user32.MessageBoxW(None, "O T-Embed PC já está aberto.", APP, 0x40)
        return 0

    settings = Settings()
    handler = logging.handlers.RotatingFileHandler(os.path.join(DATA, "registro.txt"), maxBytes=512_000,
                                                   backupCount=1, encoding="utf-8")
    logging.basicConfig(level=logging.INFO, handlers=[handler], format="%(asctime)s %(levelname)s %(message)s")
    logging.getLogger("httpx2").setLevel(logging.WARNING)

    cached: dict[tuple[str, str], Claude] = {}

    def planner():
        identity = (settings.key, settings.model)
        if not identity[0]:
            return None
        if identity not in cached:
            cached.clear()
            cached[identity] = Claude(*identity)
        return cached[identity]

    received = os.path.join(os.path.expanduser("~"), "Documents", "T-Embed AI")
    computer = Computer(received)
    window = Window(settings, minimized=args.minimizado)
    helper = core.Assistant(recognizer, computer, planner, (SpeechError, ClaudeError, ActionError), window.notify)
    helper.ask = window.ask
    window.on_typed = helper.typed

    voices = tempfile.mkdtemp(prefix="tembed-voz-")
    stop = threading.Event()

    def work():
        ctypes.windll.ole32.CoInitializeEx(None, 2)  # o ShellExecute precisa de COM nesta thread
        computer.refresh()
        helper.work()

    threads = [threading.Thread(target=work, daemon=True), threading.Thread(target=helper.load, daemon=True),
               threading.Thread(target=core.serve, args=(helper, received, voices, stop, window.notify), daemon=True)]
    for thread in threads:
        thread.start()
    window.run(received)
    stop.set()
    helper.stop()
    threads[2].join(2)
    return 0


if __name__ == "__main__":
    sys.exit(main())
