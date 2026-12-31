"""Uses the app on an emulator as a person would, with the firmware on the
simulator in the place of the board, and saves the screens.

    walk.py <sim> <debug apk> <output folder>
"""
import hashlib
import os
import re
import shutil
import subprocess
import sys
import time
import xml.etree.ElementTree as ET
from pathlib import Path

SIM, APK, OUT = sys.argv[1], sys.argv[2], Path(sys.argv[3])
APP = "io.github.gianbello2007.tembed.teste"
PORT = 7777
CARD = Path("/tmp/cartao-app")
OUT.mkdir(parents=True, exist_ok=True)


def adb(*args, check=True, binary=False):
    done = subprocess.run(["adb", *args], capture_output=True, timeout=120)
    if check and done.returncode != 0:
        raise RuntimeError(f"adb {args}: {done.stdout.decode()} {done.stderr.decode()}")
    return done.stdout if binary else done.stdout.decode(errors="replace")


def shell(command, check=True):
    return adb("shell", command, check=check)


def shot(name):
    (OUT / f"{name}.png").write_bytes(adb("exec-out", "screencap", "-p", binary=True))
    print("tela", name, flush=True)


def nodes():
    for _ in range(5):
        shell("uiautomator dump /sdcard/ui.xml", check=False)
        text = shell("cat /sdcard/ui.xml", check=False)
        try:
            return list(ET.fromstring(text[text.index("<?xml"):]).iter("node"))
        except (ValueError, ET.ParseError):
            time.sleep(1)
    return []


def find(what, timeout=25):
    """The place of a text or description (a regular expression)."""
    end = time.time() + timeout
    while True:
        seen = nodes()
        for node in seen:
            for key in ("text", "content-desc"):
                if re.fullmatch(what, node.get(key, ""), re.S):
                    x0, y0, x1, y1 = map(int, re.findall(r"\d+", node.get("bounds")))
                    return x0, y0, x1, y1
        if time.time() > end:
            shot("falha")
            raise SystemExit(f"Não achei {what!r}; na tela: {[n.get('text') or n.get('content-desc') for n in seen]}")
        time.sleep(0.5)


def tap(what, dx=0.5, dy=0.5):
    x0, y0, x1, y1 = find(what)
    shell(f"input tap {x0 + (x1 - x0) * dx:.0f} {y0 + (y1 - y0) * dy:.0f}")
    time.sleep(0.8)


def wait_file(path, data, timeout=60):
    end = time.time() + timeout
    while not (path.exists() and path.read_bytes() == data):
        if time.time() > end:
            shot("falha")
            raise SystemExit(f"{path} não chegou inteiro")
        time.sleep(0.5)


shutil.rmtree(CARD, ignore_errors=True)
shutil.copytree(Path(__file__).parents[2] / "tests/sim/card", CARD)
photo = os.urandom(5_000_000)
(CARD / "foto da feira.jpg").write_bytes(photo)
board = subprocess.Popen([SIM, "--serve", str(PORT), str(CARD), "10.0.2.2"], stdout=subprocess.DEVNULL)
try:
    adb("install", "-r", APK)
    shell("settings put global device_name 'Celular da Gi'")
    shell("settings put secure show_ime_with_hard_keyboard 0")
    shell("cmd uimode night yes")
    shell("logcat -c", check=False)

    # First time: what it says before there is a board.
    shell(f"am start -W -n {APP}/io.github.gianbello2007.tembed.MainActivity")
    find("Vamos conectar|Bluetooth desligado|Conectar um T-Embed")
    time.sleep(1)
    shot("01-primeira-vez")
    for permission in ("BLUETOOTH_SCAN", "BLUETOOTH_CONNECT", "POST_NOTIFICATIONS"):
        shell(f"pm grant {APP} android.permission.{permission}")
    shell(f"am force-stop {APP}")

    start = f"am start -W -n {APP}/io.github.gianbello2007.tembed.MainActivity --es sim 10.0.2.2:{PORT}"
    shell(start)
    find("Firmware")
    find("Bluetooth · resposta em .* ms")
    time.sleep(3)
    shot("02-aparelho")

    tap("Controle remoto")
    find("Clique")
    time.sleep(2)
    shot("03-controle")
    knob = find("Botão giratório")
    x0, y0, x1, y1 = knob
    cx, cy, r = (x0 + x1) // 2, (y0 + y1) // 2, (x1 - x0) // 2
    # A quarter of a turn, as a thumb does it.
    shell(f"input swipe {cx} {cy - int(r * 0.75)} {cx + int(r * 0.75)} {cy} 500")
    time.sleep(1.5)
    shot("04-girou")
    for _ in range(6):  # and back to the first app, one step at a time
        shell(f"input tap {cx - int(r * 0.8)} {cy}")
    for _ in range(3):  # Chat, a new conversation, the message
        shell(f"input tap {cx} {cy}")
        time.sleep(1.2)
    find("Escreva no T-Embed")
    tap("Escreva no T-Embed")
    shell("input text 'Oi%sT-Embed'")
    time.sleep(1)
    tap("Pôr o texto no T-Embed")
    time.sleep(1.5)
    shot("05-escrevendo")
    shell("input keyevent 4")  # the keyboard of the phone
    time.sleep(1)
    shot("06-escreveu")
    shell("input keyevent 4")
    time.sleep(1)

    tap("Arquivos")
    find("foto da feira.jpg")
    shot("07-arquivos")
    tap("Opções de foto da feira.jpg")
    find("Baixar para o celular")
    time.sleep(0.7)
    shot("08-opcoes")
    tap("Baixar para o celular")
    time.sleep(0.6)
    shot("09-baixando")
    find("1 arquivo pronto", 60)
    got = shell("sha256sum '/sdcard/Download/T-Embed/foto da feira.jpg'").split()[0]
    assert got == hashlib.sha256(photo).hexdigest(), "o arquivo baixado é outro"
    tap("Dispensar")

    # Sharing from another app.  The shell cannot lend a file of its own, so
    # it is the one just downloaded, which the folder already has.
    rows = shell("content query --uri content://media/external/downloads --projection _id:_display_name")
    photo_id = re.search(r"_id=(\d+), _display_name=foto da feira.jpg", rows).group(1)
    shell(
        f"am start -W -a android.intent.action.SEND -t image/jpeg"
        f" --eu android.intent.extra.STREAM content://media/external/downloads/{photo_id}"
        f" -n {APP}/io.github.gianbello2007.tembed.MainActivity"
    )
    find("Guardar 1 arquivo nesta pasta.")
    shot("10-compartilhou")
    tap("Guardar")
    find("Já existe aqui")
    shot("10-ja-existe")
    tap("Manter os dois")
    wait_file(CARD / "foto da feira (2).jpg", photo)
    find("1 arquivo pronto")
    tap("Ver")
    find("Transferências")
    time.sleep(0.7)
    shot("11-transferencias")
    shell("input keyevent 4")
    time.sleep(0.7)

    # The board goes away and comes back.
    tap("Aparelho")
    board.kill()
    board.wait()
    find("Conectando…|Esperando o T-Embed")
    shot("12-sem-conexao")
    board = subprocess.Popen([SIM, "--serve", str(PORT), str(CARD), "10.0.2.2"], stdout=subprocess.DEVNULL)
    find("Firmware")
    shell("cmd uimode night no")
    time.sleep(3)
    shot("13-claro")
    tap("Controle remoto")
    shell("settings put system accelerometer_rotation 0")
    shell("settings put system user_rotation 1")
    time.sleep(3)
    shot("14-deitado")
    shell("settings put system user_rotation 0")
    time.sleep(3)
    shot("15-em-pe")
    print("App OK")
finally:
    board.kill()
    log = adb("logcat", "-d", "-s", "AndroidRuntime:E", "System.err:W", check=False)
    (OUT / "logcat.txt").write_text(log)
    if "FATAL EXCEPTION" in log:
        print(log)
        raise SystemExit("O aplicativo fechou sozinho")
