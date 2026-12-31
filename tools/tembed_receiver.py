#!/usr/bin/env python3
"""Receptor de arquivos do T-Embed AI (protocolo USB CDC, versão 1).

Recebe no computador os arquivos que você envia da placa pela USB
(Início → USB → Enviar arquivo, Arquivos → "Enviar ao computador" ou o comando
`send` do Terminal).  Ligar o cabo não dá à placa acesso ao computador: nada é
gravado aqui sem este programa rodando, e cada arquivo vai só para a pasta
escolhida, com o nome limpo (sem pastas, sem caracteres proibidos) e sem
sobrescrever nada que já exista (a menos que você use --sobrescrever).

Uso:
    python tembed_receiver.py                      # detecta a placa, salva em ./recebidos
    python tembed_receiver.py --pasta ~/Downloads/tembed
    python tembed_receiver.py --porta COM5         # Windows
    python tembed_receiver.py --porta /dev/ttyACM0 # Linux
    python tembed_receiver.py --listar             # mostra as portas encontradas

Requer Python 3.8+ e pyserial (pip install pyserial).

Protocolo (little endian):
    quadro = A5 5A | tipo u8 | seq u32 | tamanho u16 | dados | crc32 u32
    (CRC-32 do zlib sobre tipo..dados).  HELLO → HELLO_ACK; a placa oferece
    (OFFER), este programa aceita (ACCEPT) ou recusa (REJECT); blocos DATA
    numerados são confirmados um a um (ACK, ou NAK para pedir de novo); END
    traz tamanho e CRC-32 do arquivo inteiro; DONE devolve o resultado.
"""

from __future__ import annotations

import argparse
import os
import shutil
import struct
import sys
import time
import zlib

PROTOCOL_VERSION = 1
MAGIC = b"\xA5\x5A"
HEADER = 9
MAX_PAYLOAD = 4096

HELLO, HELLO_ACK = 0x01, 0x02
OFFER, ACCEPT, REJECT = 0x10, 0x11, 0x12
DATA, ACK, NAK = 0x20, 0x21, 0x22
END, DONE = 0x30, 0x31
CANCEL = 0x40

DONE_OK, DONE_CRC, DONE_SIZE, DONE_WRITE = 0, 1, 2, 3

ESPRESSIF_VID = 0x303A
PID_USB_MODE = 0x4005  # TinyUSB CDC + HID (modo USB da placa)
PID_CONSOLE = 0x1001   # USB Serial/JTAG (modo console, Web Flasher)

HELLO_INTERVAL = 1.0
STALL_TIMEOUT = 15.0

WINDOWS_RESERVED = {"CON", "PRN", "AUX", "NUL"} | {f"COM{i}" for i in range(1, 10)} | {
    f"LPT{i}" for i in range(1, 10)}


def crc32(data: bytes, value: int = 0) -> int:
    return zlib.crc32(data, value) & 0xFFFFFFFF


def encode(frame_type: int, seq: int, payload: bytes = b"") -> bytes:
    if len(payload) > MAX_PAYLOAD:
        raise ValueError("payload too large")
    body = struct.pack("<BIH", frame_type, seq & 0xFFFFFFFF, len(payload)) + payload
    return MAGIC + body + struct.pack("<I", crc32(body))


class Decoder:
    """Splits a byte stream into valid frames; resynchronises after errors."""

    def __init__(self) -> None:
        self.buffer = bytearray()
        self.bad = 0

    def feed(self, data: bytes):
        self.buffer += data
        frames = []
        while True:
            start = self.buffer.find(MAGIC)
            if start < 0:
                # Keep a trailing first magic byte; drop everything else.
                keep = 1 if self.buffer.endswith(MAGIC[:1]) else 0
                del self.buffer[:len(self.buffer) - keep]
                break
            if start:
                del self.buffer[:start]
            if len(self.buffer) < HEADER:
                break
            frame_type, seq, length = struct.unpack_from("<BIH", self.buffer, 2)
            if length > MAX_PAYLOAD:
                self.bad += 1
                del self.buffer[:1]
                continue
            total = HEADER + length + 4
            if len(self.buffer) < total:
                break
            body = bytes(self.buffer[2:HEADER + length])
            (expected,) = struct.unpack_from("<I", self.buffer, HEADER + length)
            if crc32(body) != expected:
                self.bad += 1
                del self.buffer[:1]  # look for the next frame inside these bytes
                continue
            frames.append((frame_type, seq, body[7:]))
            del self.buffer[:total]
        return frames


def safe_name(name: str) -> str:
    """Basename only, without characters Windows, macOS or Linux reject."""
    name = name.replace("\\", "/").split("/")[-1]
    name = "".join(ch for ch in name if ch >= " " and ch not in '<>:"|?*\x7f')
    name = name.strip().rstrip(". ")
    if name in ("", ".", ".."):
        name = "arquivo"
    if name.split(".")[0].upper() in WINDOWS_RESERVED:
        name = "_" + name
    if len(name.encode("utf-8")) > 180:
        stem, ext = os.path.splitext(name)
        while len((stem + ext).encode("utf-8")) > 180 and stem:
            stem = stem[:-1]
        name = stem + ext
    return name


def unique_name(folder: str, name: str, overwrite: bool = False) -> str:
    def taken(candidate: str) -> bool:
        path = os.path.join(folder, candidate)
        return os.path.exists(path + ".part") or (not overwrite and os.path.exists(path))

    if not taken(name):
        return name
    stem, ext = os.path.splitext(name)
    n = 2
    while taken(f"{stem} ({n}){ext}"):
        n += 1
    return f"{stem} ({n}){ext}"


def human(size: float) -> str:
    for unit in ("B", "KB", "MB", "GB"):
        if size < 1024 or unit == "GB":
            return f"{size:.0f} {unit}" if unit == "B" else f"{size:.1f} {unit}".replace(".", ",")
        size /= 1024
    return f"{size} B"


class Transfer:
    def __init__(self, transfer_id: int, size: int, name: str, saved: str, path: str) -> None:
        self.id = transfer_id
        self.size = size
        self.name = name
        self.saved = saved
        self.path = path
        self.part = path + ".part"
        self.handle = open(self.part, "wb")
        self.expected = 0
        self.received = 0
        self.crc = 0
        self.started = time.monotonic()
        self.last_frame = self.started
        self.last_progress = 0.0

    def discard(self) -> None:
        try:
            self.handle.close()
        except OSError:
            pass
        try:
            os.remove(self.part)
        except OSError:
            pass


class Receiver:
    """Receiver state machine; `transport` has read(timeout) and write(data)."""

    HELLO_NAME = b"TEMBED-RX"  # the PC assistant (pc/tembed_pc) says TEMBED-PC
    HELLO_EXTRA = b""          # and which requests it knows

    def __init__(self, transport, folder: str, overwrite: bool = False, log=print, progress=True) -> None:
        self.transport = transport
        self.folder = folder
        self.overwrite = overwrite
        self.log = log
        self.show_progress = progress
        self.decoder = Decoder()
        self.transfer: Transfer | None = None
        self.connected = False
        self.device = ""
        self.last_hello = 0.0
        self.finished = {}  # id → DONE payload, to answer a repeated END
        self.results = []   # (name, saved path or None, status text)
        os.makedirs(folder, exist_ok=True)

    # ------------------------------------------------------------ I/O
    def send(self, frame_type: int, seq: int = 0, payload: bytes = b"") -> None:
        self.transport.write(encode(frame_type, seq, payload))

    @staticmethod
    def id_payload(transfer_id: int, extra: bytes = b"") -> bytes:
        return struct.pack("<I", transfer_id) + extra

    def step(self, timeout: float = 0.05) -> None:
        now = time.monotonic()
        if self.transfer is None and now - self.last_hello >= HELLO_INTERVAL:
            self.send(HELLO, 0, self.HELLO_NAME + bytes([PROTOCOL_VERSION]) + self.HELLO_EXTRA)
            self.last_hello = now
        data = self.transport.read(timeout)
        if data:
            bad_before = self.decoder.bad
            for frame in self.decoder.feed(data):
                self.handle(*frame)
            if self.decoder.bad > bad_before and self.transfer is not None:
                # A damaged block: ask for the expected one right away.
                self.send(NAK, self.transfer.expected, self.id_payload(self.transfer.id))
        if self.transfer is not None and time.monotonic() - self.transfer.last_frame > STALL_TIMEOUT:
            self.log(f"\n✗ {self.transfer.name}: a placa parou de enviar; arquivo parcial apagado.")
            self.results.append((self.transfer.name, None, "interrompido"))
            self.transfer.discard()
            self.transfer = None

    # ------------------------------------------------------------ frames
    def handle(self, frame_type: int, seq: int, payload: bytes) -> None:
        if self.transfer is not None:
            self.transfer.last_frame = time.monotonic()
        if frame_type == HELLO_ACK:
            self.on_hello_ack(payload)
        elif frame_type == OFFER:
            self.on_offer(payload)
        elif frame_type == DATA:
            self.on_data(seq, payload)
        elif frame_type == END:
            self.on_end(payload)
        elif frame_type == CANCEL:
            self.on_cancel(payload)

    def on_hello_ack(self, payload: bytes) -> None:
        if len(payload) < 3:
            return
        version = payload[0]
        (block,) = struct.unpack_from("<H", payload, 1)
        device = payload[3:].decode("utf-8", "replace")
        if not self.connected or device != self.device:
            self.connected = True
            self.device = device
            note = "" if version == PROTOCOL_VERSION else f" (atenção: protocolo v{version}, este programa é v{PROTOCOL_VERSION})"
            self.log(f"Conectado a {device or 'T-Embed'}: blocos de {block} bytes{note}.")
            self.log(f"Aguardando arquivos. Pasta: {os.path.abspath(self.folder)}")

    def on_offer(self, payload: bytes, folder: str | None = None) -> None:
        if len(payload) < 11:
            return
        folder = folder or self.folder
        transfer_id, size, _block, name_length = struct.unpack_from("<IIHB", payload, 0)
        name = payload[11:11 + name_length].decode("utf-8", "replace")
        current = self.transfer
        if current is not None:
            if current.id == transfer_id and current.expected == 0:
                self.send(ACCEPT, 0, self.id_payload(transfer_id, current.saved.encode("utf-8")[:200]))
                return
            if current.id == transfer_id:
                return
            self.log(f"\n✗ {current.name}: a placa começou outro envio; arquivo parcial apagado.")
            current.discard()
            self.transfer = None
        try:
            free = shutil.disk_usage(folder).free
        except OSError:
            free = None
        if free is not None and size + 1024 * 1024 > free:
            self.send(REJECT, 0, self.id_payload(transfer_id, b"sem espaco no computador"))
            self.log(f"✗ {name}: recusado, faltaria espaço em disco ({human(size)}).")
            return
        saved = unique_name(folder, safe_name(name), self.overwrite)
        path = os.path.join(folder, saved)
        try:
            self.transfer = Transfer(transfer_id, size, name, saved, path)
        except OSError as error:
            self.send(REJECT, 0, self.id_payload(transfer_id, b"erro ao criar o arquivo"))
            self.log(f"✗ {name}: não foi possível criar {path}: {error}")
            return
        self.send(ACCEPT, 0, self.id_payload(transfer_id, saved.encode("utf-8")[:200]))
        renamed = "" if saved == name else f" (salvo como {saved})"
        self.log(f"↓ Recebendo {name} ({human(size)}){renamed}")

    def on_data(self, seq: int, payload: bytes) -> None:
        t = self.transfer
        if t is None:
            return
        if seq == t.expected:
            if t.received + len(payload) > t.size:
                self.send(CANCEL, 0, self.id_payload(t.id, b"dados alem do tamanho anunciado"))
                self.log(f"\n✗ {t.name}: a placa enviou mais dados do que anunciou; cancelado.")
                self.results.append((t.name, None, "tamanho excedido"))
                t.discard()
                self.transfer = None
                return
            try:
                t.handle.write(payload)
            except OSError as error:
                self.send(CANCEL, 0, self.id_payload(t.id, b"erro ao gravar no computador"))
                self.log(f"\n✗ {t.name}: erro ao gravar ({error}); cancelado.")
                self.results.append((t.name, None, "erro de gravação"))
                t.discard()
                self.transfer = None
                return
            t.received += len(payload)
            t.crc = crc32(payload, t.crc)
            t.expected += 1
            self.send(ACK, seq, self.id_payload(t.id))
            self.progress(t)
        elif seq < t.expected:
            self.send(ACK, seq, self.id_payload(t.id))  # our ACK was lost: confirm again
        else:
            self.send(NAK, t.expected, self.id_payload(t.id))

    def on_end(self, payload: bytes) -> None:
        if len(payload) < 12:
            return
        transfer_id, size, crc = struct.unpack_from("<III", payload, 0)
        t = self.transfer
        if t is None or t.id != transfer_id:
            if transfer_id in self.finished:
                self.send(DONE, 0, self.finished[transfer_id])  # our DONE was lost
            return
        status = DONE_OK
        try:
            t.handle.close()
        except OSError:
            status = DONE_WRITE
        if status == DONE_OK and (size != t.received or size != t.size):
            status = DONE_SIZE
        elif status == DONE_OK and crc != t.crc:
            status = DONE_CRC
        saved = t.saved
        if status == DONE_OK:
            try:
                if not self.overwrite and os.path.exists(t.path):
                    folder = os.path.dirname(t.path)
                    saved = unique_name(folder, t.saved)
                    t.path = os.path.join(folder, saved)
                os.replace(t.part, t.path)
            except OSError:
                status = DONE_WRITE
        if status != DONE_OK:
            t.discard()
        reply = self.id_payload(t.id, bytes([status]) + saved.encode("utf-8")[:200])
        self.finished[t.id] = reply
        if len(self.finished) > 16:
            self.finished.pop(next(iter(self.finished)))
        self.send(DONE, 0, reply)
        elapsed = max(time.monotonic() - t.started, 1e-6)
        if status == DONE_OK:
            self.log(f"\r✓ {t.name}: {human(t.size)} em {elapsed:.1f} s ({human(t.size / elapsed)}/s) → {t.path}")
            self.results.append((t.name, t.path, "ok"))
            self.completed(t)
        else:
            why = {DONE_CRC: "CRC diferente", DONE_SIZE: "tamanho diferente", DONE_WRITE: "erro de gravação"}[status]
            self.log(f"\n✗ {t.name}: {why}; arquivo parcial apagado.")
            self.results.append((t.name, None, why))
        self.transfer = None

    def completed(self, t: Transfer) -> None:
        """Hook: a file arrived whole and has its final name."""

    def on_cancel(self, payload: bytes) -> None:
        t = self.transfer
        if t is None or len(payload) < 4 or struct.unpack_from("<I", payload, 0)[0] != t.id:
            return
        reason = payload[4:].decode("utf-8", "replace") or "sem motivo"
        self.log(f"\n✗ {t.name}: cancelado na placa ({reason}); arquivo parcial apagado.")
        self.results.append((t.name, None, "cancelado"))
        t.discard()
        self.transfer = None

    def progress(self, t: Transfer) -> None:
        now = time.monotonic()
        if not self.show_progress or (now - t.last_progress < 0.25 and t.received < t.size):
            return
        t.last_progress = now
        fraction = t.received / t.size if t.size else 1.0
        bar = "█" * int(fraction * 24) + "·" * (24 - int(fraction * 24))
        sys.stdout.write(f"\r  {bar} {fraction * 100:5.1f}%  {human(t.received)} de {human(t.size)}")
        sys.stdout.flush()


class SerialTransport:
    def __init__(self, port: str) -> None:
        import serial  # pyserial

        self.serial = serial.Serial()
        self.serial.port = port
        self.serial.baudrate = 115200  # ignored by USB CDC, required by the API
        self.serial.timeout = 0.05
        self.serial.write_timeout = 2
        # DTR on (the board only sends while a program has the port open);
        # RTS off, so the board never interprets the open as a reset request.
        self.serial.dtr = True
        self.serial.rts = False
        self.serial.open()

    def read(self, timeout: float) -> bytes:
        data = self.serial.read(max(1, self.serial.in_waiting))
        if self.serial.in_waiting:
            data += self.serial.read(self.serial.in_waiting)
        return data

    def write(self, data: bytes) -> None:
        self.serial.write(data)

    def close(self) -> None:
        self.serial.close()


def find_ports():
    from serial.tools import list_ports

    usb_mode, console = [], []
    for port in list_ports.comports():
        if port.vid != ESPRESSIF_VID:
            continue
        if port.pid == PID_USB_MODE or (port.product or "").startswith("T-Embed"):
            usb_mode.append(port)
        elif port.pid == PID_CONSOLE:
            console.append(port)
    return usb_mode, console


def pick_port(explicit: str | None) -> str | None:
    if explicit:
        return explicit
    waiting_note = False
    while True:
        usb_mode, console = find_ports()
        if len(usb_mode) == 1:
            return usb_mode[0].device
        if len(usb_mode) > 1:
            print("Mais de uma placa no modo USB: escolha com --porta.")
            for port in usb_mode:
                print(f"  {port.device}  {port.description}")
            return None
        if not waiting_note:
            if console:
                print(f"A placa está no modo console ({console[0].device}). Na placa, abra Início → USB → "
                      "Ativar modo USB; este programa espera ela aparecer.")
            else:
                print("Nenhuma placa T-Embed encontrada. Conecte o cabo e ative o modo USB na placa "
                      "(Início → USB); este programa espera ela aparecer.")
            waiting_note = True
        time.sleep(1.0)


def main(argv=None) -> int:
    parser = argparse.ArgumentParser(description="Recebe arquivos enviados pelo T-Embed AI pela USB.")
    parser.add_argument("--porta", "--port", dest="port", help="porta serial (ex.: COM5, /dev/ttyACM0)")
    parser.add_argument("--pasta", "--out", dest="folder", default="recebidos",
                        help="pasta onde salvar (padrão: ./recebidos)")
    parser.add_argument("--sobrescrever", "--overwrite", dest="overwrite", action="store_true",
                        help="substitui arquivos com o mesmo nome (padrão: cria 'nome (2).ext')")
    parser.add_argument("--uma-vez", "--once", dest="once", action="store_true",
                        help="encerra depois do primeiro arquivo")
    parser.add_argument("--listar", "--list", dest="list", action="store_true", help="lista as portas e sai")
    args = parser.parse_args(argv)

    try:
        import serial  # noqa: F401
    except ImportError:
        print("Falta o pyserial. Instale com:  pip install pyserial")
        return 2

    if args.list:
        usb_mode, console = find_ports()
        for port in usb_mode:
            print(f"{port.device}  modo USB (pronta para receber)  {port.description}")
        for port in console:
            print(f"{port.device}  modo console (ative o modo USB na placa)  {port.description}")
        if not usb_mode and not console:
            print("Nenhuma placa T-Embed encontrada.")
        return 0

    port = pick_port(args.port)
    if port is None:
        return 1
    folder = os.path.expanduser(args.folder)
    try:
        transport = SerialTransport(port)
    except Exception as error:  # pyserial raises SerialException and OSError subclasses
        print(f"Não foi possível abrir {port}: {error}")
        return 1
    print(f"Porta {port} aberta. Ctrl+C para sair.")
    receiver = Receiver(transport, folder, args.overwrite)
    try:
        while True:
            receiver.step()
            if args.once and receiver.results and receiver.transfer is None:
                break
    except KeyboardInterrupt:
        print()
    except Exception as error:  # cable unplugged, port reset, etc.
        print(f"\nConexão perdida: {error}")
    finally:
        if receiver.transfer is not None:
            receiver.transfer.discard()
            print(f"Envio de {receiver.transfer.name} interrompido; arquivo parcial apagado.")
        transport.close()
    ok = sum(1 for result in receiver.results if result[2] == "ok")
    print(f"{ok} arquivo(s) recebido(s).")
    return 0


if __name__ == "__main__":
    sys.exit(main())
