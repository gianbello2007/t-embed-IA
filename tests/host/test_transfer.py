#!/usr/bin/env python3
"""End-to-end test: firmware Sender (cdc_sim) ↔ tools/tembed_receiver.py.

Usage: python3 tests/host/test_transfer.py <path to cdc_sim>
The simulator runs the board's protocol code over a pipe; faults are injected
on both directions to exercise resends, NAKs, cancel and name handling.
"""

import importlib.util
import os
import random
import select
import subprocess
import sys
import tempfile
import time

ROOT = os.path.dirname(os.path.dirname(os.path.dirname(os.path.abspath(__file__))))
spec = importlib.util.spec_from_file_location("tembed_receiver", os.path.join(ROOT, "tools", "tembed_receiver.py"))
rx = importlib.util.module_from_spec(spec)
spec.loader.exec_module(rx)


class PipeTransport:
    def __init__(self, process):
        self.process = process
        self.fd = process.stdout.fileno()
        self.eof = False

    def read(self, timeout):
        if self.eof:
            time.sleep(timeout)
            return b""
        ready, _, _ = select.select([self.fd], [], [], timeout)
        if not ready:
            return b""
        data = os.read(self.fd, 65536)
        if not data:
            self.eof = True
        return data

    def write(self, data):
        try:
            self.process.stdin.write(data)
            self.process.stdin.flush()
        except (BrokenPipeError, ValueError):
            pass


def run(sim, files, out_dir, *flags, overwrite=False):
    process = subprocess.Popen([sim, *flags, *files], stdin=subprocess.PIPE, stdout=subprocess.PIPE,
                               stderr=subprocess.PIPE)
    logs = []
    receiver = rx.Receiver(PipeTransport(process), out_dir, overwrite, log=logs.append, progress=False)
    deadline = time.monotonic() + 90
    while time.monotonic() < deadline:
        receiver.step(0.02)
        if process.poll() is not None and receiver.transport.eof:
            break
    else:
        process.kill()
        raise AssertionError("simulator did not finish: " + "\n".join(logs))
    process.stdin.close()
    stderr = process.stderr.read().decode("utf-8", "replace")
    results = [line.split("\t") for line in stderr.splitlines() if line.startswith("RESULT\t")]
    return process.returncode, results, receiver, logs, stderr


def make(folder, name, size, seed):
    data = random.Random(seed).randbytes(size) if size else b""
    path = os.path.join(folder, name)
    with open(path, "wb") as handle:
        handle.write(data)
    return path, data


def read(path):
    with open(path, "rb") as handle:
        return handle.read()


def no_parts(folder):
    return not any(name.endswith(".part") for name in os.listdir(folder))


def test_clean(sim, tmp):
    src, out = os.path.join(tmp, "src1"), os.path.join(tmp, "out1")
    os.makedirs(src)
    sizes = {"vazio.txt": 0, "um.bin": 1, "bloco-menos-1.bin": 4095, "bloco.bin": 4096,
             "bloco-mais-1.bin": 4097, "relatório final.md": 100_000}
    made = {name: make(src, name, size, i) for i, (name, size) in enumerate(sizes.items())}
    code, results, receiver, logs, stderr = run(sim, [p for p, _ in made.values()], out, "--timeout", "300")
    assert code == 0, stderr + "\n".join(logs)
    assert len(results) == len(sizes) and all(r[2] == "done" for r in results), results
    for name, (_, data) in made.items():
        assert read(os.path.join(out, name)) == data, name
    assert all(r[4] == "0" for r in results), results  # no retries on a clean line
    assert no_parts(out)


def test_faults(sim, tmp):
    src, out = os.path.join(tmp, "src2"), os.path.join(tmp, "out2")
    os.makedirs(src)
    made = [make(src, f"ruido-{i}.bin", size, 100 + i) for i, size in enumerate((150_000, 9_000, 40_000))]
    code, results, receiver, logs, stderr = run(sim, [p for p, _ in made], out, "--timeout", "120",
                                                "--drop-out", "7", "--corrupt-out", "5", "--corrupt-in", "61")
    assert code == 0, stderr + "\n".join(logs)
    assert all(r[2] == "done" for r in results), results
    for path, data in made:
        assert read(os.path.join(out, os.path.basename(path))) == data
    assert sum(int(r[4]) for r in results) > 0, results  # faults really happened
    assert receiver.decoder.bad > 0
    assert no_parts(out)


def test_names(sim, tmp):
    src, out = os.path.join(tmp, "src3"), os.path.join(tmp, "out3")
    os.makedirs(src)
    os.makedirs(out)
    with open(os.path.join(out, "dup.txt"), "wb") as handle:
        handle.write(b"original")
    made = [make(src, name, 300, i) for i, name in enumerate(("dup.txt", "a:b?.txt", "CON.txt", "fim. "))]
    code, results, receiver, logs, stderr = run(sim, [p for p, _ in made], out)
    assert code == 0, stderr + "\n".join(logs)
    saved = [r[3] for r in results]
    assert saved == ["dup (2).txt", "ab.txt", "_CON.txt", "fim"], saved
    assert read(os.path.join(out, "dup.txt")) == b"original"  # never overwritten
    assert read(os.path.join(out, "dup (2).txt")) == made[0][1]
    assert read(os.path.join(out, "ab.txt")) == made[1][1]
    # --sobrescrever replaces instead.
    code, results, receiver, logs, stderr = run(sim, [made[0][0]], out, overwrite=True)
    assert code == 0 and results[0][3] == "dup.txt", results
    assert read(os.path.join(out, "dup.txt")) == made[0][1]


def test_cancel(sim, tmp):
    src, out = os.path.join(tmp, "src4"), os.path.join(tmp, "out4")
    os.makedirs(src)
    path, _ = make(src, "grande.bin", 60_000, 7)
    code, results, receiver, logs, stderr = run(sim, [path], out, "--cancel-after", "8192")
    assert code == 1 and results[0][2] == "cancelled", results
    assert os.listdir(out) == [], os.listdir(out)  # partial file removed
    assert any("cancelado na placa" in line for line in logs), logs


def test_decoder():
    frames = rx.encode(rx.ACK, 3, b"\x01\x00\x00\x00") + rx.encode(rx.DATA, 9, b"\xA5\x5A" * 10)
    damaged = bytearray(frames)
    damaged[12] ^= 0xFF
    decoder = rx.Decoder()
    got = decoder.feed(b"\x00\xA5" + bytes(damaged[:20])) + decoder.feed(bytes(damaged[20:]))
    assert [(t, s) for t, s, _ in got] == [(rx.DATA, 9)], got  # first frame damaged, second recovered
    assert decoder.bad >= 1
    assert rx.safe_name("../../etc/passwd") == "passwd"
    assert rx.safe_name("C:\\Users\\x\\nota.txt") == "nota.txt"
    assert rx.safe_name("") == "arquivo"
    assert rx.safe_name("lpt1") == "_lpt1"


def main():
    sim = sys.argv[1]
    test_decoder()
    with tempfile.TemporaryDirectory() as tmp:
        test_clean(sim, tmp)
        test_faults(sim, tmp)
        test_names(sim, tmp)
        test_cancel(sim, tmp)
    print("transfer tests OK")


if __name__ == "__main__":
    main()
