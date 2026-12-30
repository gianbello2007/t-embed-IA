#!/usr/bin/env python3
"""Confere o T-Embed PC instalado num Windows de verdade (roda no CI).

Abre programas e o navegador, tecla, lê uma fala gravada e monta a janela.
Uso: python tests/pc/windows_check.py <pasta para as imagens>
"""

import ctypes
import http.server
import os
import re
import sys
import threading
import time

APP = os.path.join(os.environ["LOCALAPPDATA"], "T-Embed PC", "app")
sys.path.insert(0, APP)

from tembed_pc import actions, phrases, windows  # noqa: E402
from tembed_pc.settings import Settings  # noqa: E402
from tembed_pc.speech import Recognizer  # noqa: E402
from tembed_pc.window import Window  # noqa: E402

HERE = os.path.dirname(os.path.abspath(__file__))
OUT = sys.argv[1]
user32 = ctypes.windll.user32


def shot(name):
    from PIL import ImageGrab

    ImageGrab.grab().save(os.path.join(OUT, name + ".png"))


def check_apps(computer):
    computer.refresh()
    print(len(computer.apps), "aplicativos:", sorted(computer.apps)[:60])
    assert computer.apps, "Get-StartApps não devolveu nada"
    for spoken in ("bloco de notas", "chrome", "edge", "gerenciador de tarefas"):
        print(f"  {spoken!r} → {computer.find_app(spoken)!r}")
    assert computer.find_app("bloco de notas"), "o Bloco de Notas não foi encontrado"
    assert not computer.find_app("um programa que não existe")


def check_typing(computer):
    """Abre o Bloco de Notas pelo pedido falado e digita nele."""
    text = "Olá, ação! 100% “certo” 😀"
    plan = phrases.understand("abra o bloco de notas", computer.find_app)
    computer.start()
    for action in (*plan.actions, actions.build("digitar", text=text)):
        computer.run(action)
    time.sleep(1)
    shot("bloco-de-notas")
    computer.run(actions.build("atalho", "selecionar tudo"))
    computer.run(actions.build("atalho", "copiar"))
    time.sleep(0.5)
    import tkinter

    root = tkinter.Tk()
    copied = root.clipboard_get()
    root.destroy()
    assert copied.strip() == text, copied


def skip_first_run():
    """Numa máquina nova o Chrome e o Edge abrem a tela de boas-vindas antes
    da página; o computador de uma pessoa já passou por ela."""
    import winreg

    chrome = os.path.join(os.environ["LOCALAPPDATA"], "Google", "Chrome", "User Data")
    os.makedirs(chrome, exist_ok=True)
    open(os.path.join(chrome, "First Run"), "w").close()
    with winreg.CreateKey(winreg.HKEY_CURRENT_USER, r"Software\Policies\Microsoft\Edge") as key:
        winreg.SetValueEx(key, "HideFirstRunExperience", 0, winreg.REG_DWORD, 1)


def check_browser(computer):
    """O navegador escolhido e o padrão pedem mesmo o endereço."""
    skip_first_run()
    seen = []

    class Page(http.server.BaseHTTPRequestHandler):
        def do_GET(self):
            seen.append(self.path)
            self.send_response(200)
            self.end_headers()
            self.wfile.write(b"ok")

        def log_message(self, *args):
            pass

    server = http.server.ThreadingHTTPServer(("127.0.0.1", 0), Page)
    threading.Thread(target=server.serve_forever, daemon=True).start()
    for browser in ("chrome", "edge", ""):
        path = f"/teste-{browser or 'padrao'}"
        computer.run(actions.build("abrir_site", f"http://localhost:{server.server_port}{path}", browser=browser))
        deadline = time.monotonic() + 40
        while path not in seen and time.monotonic() < deadline:
            time.sleep(0.2)
        print(f"  navegador {browser or 'padrão'}: {'ok' if path in seen else 'NÃO ABRIU'}")
        if browser:  # o runner pode não ter navegador padrão definido
            assert path in seen, f"{browser}: {windows.window_title(user32.GetForegroundWindow())!r}"
    server.shutdown()


def look_first_result(computer):
    """Só informa: o atalho do DuckDuckGo para o primeiro resultado depende
    de um site de fora, então não derruba o teste."""
    computer.run(actions.build("abrir_primeiro_resultado", text="Netshoes", browser="chrome"))
    time.sleep(12)
    print("  janela depois de abrir o primeiro resultado:",
          ascii(windows.window_title(user32.GetForegroundWindow())))
    shot("primeiro-resultado")


def check_keys(computer):
    for mode, amount in (("definir", 30), ("aumentar", 0), ("mudo", 0), ("mudo", 0)):
        computer.run(actions.build("volume", mode, amount=amount))
    computer.run(actions.build("midia", "tocar ou pausar"))
    computer.run(actions.build("abrir_pasta", "downloads"))
    time.sleep(3)
    shot("pasta")


def check_speech():
    recognizer = Recognizer()
    started = time.monotonic()
    recognizer.load()
    loaded = time.monotonic()
    heard = recognizer.transcribe(os.path.join(HERE, "fala.wav"))
    print(f"  modelo em {loaded - started:.1f} s, fala em {time.monotonic() - loaded:.1f} s: {heard!r}")
    plan = phrases.understand(heard, lambda name: "Google Chrome" if "chrome" in name.lower() else "")
    print("  plano:", plan and [action.label for action in plan.actions])
    assert re.search("chrome", heard, re.I) and re.search("pesquis", heard, re.I), heard


def check_window():
    settings = Settings()
    settings.key = "sk-ant-teste-1234"
    assert Settings().key == "sk-ant-teste-1234"
    settings.autostart = True
    assert settings.autostart
    settings.autostart = False
    assert not settings.autostart
    window = Window(settings)
    window.notify("board", state="connected")
    window.notify("heard", text="Abra o Chrome e pesquise receita de pão")
    window.notify("result", heard="", detail="Pesquisar “receita de pão” no Google no Chrome", ok=True)
    window.notify("heard", text="Abra o Fotochope")
    window.notify("result", heard="", detail="Não achei “Fotochope” no menu Iniciar.", ok=False)
    window.root.attributes("-topmost", True)
    window.root.after(1500, lambda: (shot("janela"), window.root.destroy()))
    window.run(OUT)
    settings.key = ""
    assert not Settings().key


def main():
    os.makedirs(OUT, exist_ok=True)
    computer = windows.Computer()
    failed = []
    for name, check in (("aplicativos", lambda: check_apps(computer)), ("teclado", lambda: check_typing(computer)),
                        ("navegador", lambda: check_browser(computer)), ("primeiro resultado", lambda: look_first_result(computer)),
                        ("volume e pastas", lambda: check_keys(computer)),
                        ("fala", check_speech), ("janela", check_window)):
        print(f"== {name}", flush=True)
        try:
            check()
        except Exception as error:
            import traceback

            traceback.print_exc()
            shot("erro-" + name.split()[0])
            failed.append(f"{name}: {error!r}")
    print("FALHOU:" if failed else "tudo certo", *failed, sep="\n  ")
    return 1 if failed else 0


if __name__ == "__main__":
    sys.exit(main())
