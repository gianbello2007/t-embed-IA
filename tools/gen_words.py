#!/usr/bin/env python3
"""Build data/words/pt.bin, the Portuguese word list of the smart keyboard.

Source: the Portuguese and English lists of wordfreq 3.1.1 (Robyn Speer),
data under CC BY-SA 4.0, downloaded from PyPI and checked by SHA-256.  Only
the data files are read; nothing from the package runs.  See
data/words/LICENSE.md.

  pip install msgpack && python3 tools/gen_words.py [wordfreq wheel]

Format (little endian), read by src/text/WordPredictor.cpp:
  "TWP1", u32 words, u32 blocks, u32 bytes of words
  u8 next[27][27][27]   255 * P(letter | two letters before), 0 = word edge
  u32 offset[blocks]    of every 64th word
  words                 u8 cost, u8 length, UTF-8; sorted without accents

cost: frequency in centibels below 1, divided by 3 (0 = most common).
"""
import gzip
import hashlib
import io
import struct
import subprocess
import sys
import tempfile
import unicodedata
import zipfile
from collections import defaultdict
from pathlib import Path

import msgpack

OUT = Path(__file__).resolve().parent.parent / "data" / "words" / "pt.bin"
WHEEL_SHA256 = "4b1c6ecffc6198be3396d5cf871c4423ca71c907c231348d352dd54d62b97473"
WORDS = 24000
BLOCK = 64
COST_STEP = 3
LETTERS = set("abcdefghijklmnopqrstuvwxyzáàâãéêíóôõúüç")
ONE_LETTER = set("aeoéà")
# Subjects of this device, rare in the source.  Cost in centibels.
EXTRA = {
    "wifi": 450, "bluetooth": 470, "firmware": 480, "arduino": 470, "python": 440, "javascript": 460,
    "claude": 440, "gemini": 450, "chatbot": 500, "app": 420, "bateria": 420, "encoder": 480, "microfone": 460,
    "script": 460, "terminal": 450, "código": 400, "programa": 390, "função": 400, "explique": 420, "explica": 420,
    "resuma": 440, "resumo": 420, "traduza": 440, "traduzir": 440, "corrija": 450, "calcule": 440, "crie": 420,
    "escreva": 420, "exemplo": 370, "pesquise": 440, "pesquisar": 440, "liste": 450, "sensor": 460, "placa": 420,
    "download": 460, "email": 430, "chat": 430, "site": 390, "link": 420, "online": 410, "software": 420,
    "hardware": 450, "internet": 390, "notebook": 450, "youtube": 420, "google": 410, "windows": 430,
}
# Not worth suggesting on a screen others may see.
BLOCKED = ("caralh", "foder", "fode", "foda", "porra", "puta", "puto", "bucet", "boceta", "viad", "arrombad",
           "cacete", "piroc", "xoxot", "punhet", "porno", "pornô", "xxx", "merda", "vadia", "piranha", "nazis",
           "estupr", "cuzão", "cuzao", "bicha", "boquete", "escroto", "gozada", "gozar", "putaria", "transando")


def fold(word):
    return "".join(c for c in unicodedata.normalize("NFD", word) if not unicodedata.combining(c))


def load(wheel, name):
    bands = msgpack.unpackb(gzip.decompress(wheel.read(f"wordfreq/data/{name}.msgpack.gz")), raw=False)
    return {word: band for band, words in enumerate(bands[1:]) for word in words}


def choose(pt, en):
    chosen = {}
    for word, cost in sorted(pt.items(), key=lambda item: item[1]):
        if not set(word) <= LETTERS or len(word) > 20 or (len(word) == 1 and word not in ONE_LETTER):
            continue
        if word.startswith(BLOCKED) or word == "cu":
            continue
        # English words that leak into Portuguese text.
        if word not in EXTRA and en.get(word, 9999) + 80 < cost:
            continue
        chosen[word] = cost
        if len(chosen) >= WORDS:
            break
    for word, cost in EXTRA.items():
        chosen[word] = min(cost, chosen.get(word, 9999))
    # "nao", "voce": misspellings of a far more common accented word.  Without
    # them the keyboard knows that the word needs its accent.
    best = defaultdict(lambda: 9999)
    for word, cost in chosen.items():
        best[fold(word)] = min(best[fold(word)], cost)
    return {w: c for w, c in chosen.items() if w != fold(w) or c - best[w] < 80}


def letter_model(words):
    counts = [[[0.0] * 27 for _ in range(27)] for _ in range(27)]
    for word, cost in words.items():
        weight = 10 ** (-cost / 100)
        a = b = 0
        for c in [ord(c) - 96 for c in fold(word)] + [0]:
            counts[a][b][c] += weight
            a, b = b, c
    # Pairs never seen use the last letter alone.
    single = [[sum(counts[a][b][c] for a in range(27)) for c in range(27)] for b in range(27)]
    table = bytearray()
    for a in range(27):
        for b in range(27):
            row = [counts[a][b][c] + 1e-7 * single[b][c] / (sum(single[b]) or 1) for c in range(27)]
            total = sum(row) or 1
            table += bytes(min(255, round(255 * value / total)) for value in row)
    return bytes(table)


def main():
    if len(sys.argv) > 1:
        data = Path(sys.argv[1]).read_bytes()
    else:
        with tempfile.TemporaryDirectory() as folder:
            subprocess.run([sys.executable, "-m", "pip", "download", "--no-deps", "-q", "-d", folder,
                            "wordfreq==3.1.1"], check=True)
            data = next(Path(folder).glob("wordfreq-*.whl")).read_bytes()
    if hashlib.sha256(data).hexdigest() != WHEEL_SHA256:
        sys.exit("unexpected wordfreq wheel")
    wheel = zipfile.ZipFile(io.BytesIO(data))
    words = choose(load(wheel, "large_pt"), load(wheel, "large_en"))
    body = bytearray()
    offsets = []
    for index, word in enumerate(sorted(words, key=lambda w: (fold(w), words[w], w))):
        if index % BLOCK == 0:
            offsets.append(len(body))
        text = word.encode()
        body += bytes((min(255, words[word] // COST_STEP), len(text))) + text
    OUT.parent.mkdir(parents=True, exist_ok=True)
    OUT.write_bytes(b"TWP1" + struct.pack("<III", len(words), len(offsets), len(body)) + letter_model(words) +
                    b"\0" * (-(27 ** 3) % 4) + struct.pack(f"<{len(offsets)}I", *offsets) + bytes(body))
    print(f"{OUT}: {len(words)} words, {OUT.stat().st_size} bytes")


if __name__ == "__main__":
    main()
