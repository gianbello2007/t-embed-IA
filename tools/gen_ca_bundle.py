#!/usr/bin/env python3
"""Build data/cert/x509_crt_bundle.bin, the root CA bundle used for HTTPS.

The output uses the ESP-IDF certificate bundle format read by
WiFiClientSecure::setCACertBundle() (arduino-esp32 2.0.x, esp_crt_bundle.c):

    uint16 big-endian  number of certificates
    per certificate, sorted by DER subject name:
        uint16 BE name length, uint16 BE public key length,
        subject name (DER), SubjectPublicKeyInfo (DER)

This is the layout written by ESP-IDF's
components/mbedtls/esp_crt_bundle/gen_crt_bundle.py (v4.4).

The roots in data/cert/extra_roots.pem are always added (each one must
match a SHA-256 pinned in EXTRA_ROOTS below): roots the APIs still chain to
that the Mozilla store dropped.  See that file for why.

Usage:
    pip install certifi cryptography
    python tools/gen_ca_bundle.py [path/to/cacert.pem]
    python tools/gen_ca_bundle.py --keep-bundle   # current bundle + extras

Without an argument it uses certifi's copy of the Mozilla CA store.
--keep-bundle keeps the roots already in the bundle (same Mozilla snapshot)
and only adds the extra roots.
"""
from __future__ import annotations

import struct
import sys
from pathlib import Path

from cryptography import x509
from cryptography.hazmat.primitives import hashes, serialization

ROOT = Path(__file__).resolve().parent.parent
OUT = ROOT / "data" / "cert" / "x509_crt_bundle.bin"
EXTRA = ROOT / "data" / "cert" / "extra_roots.pem"

# SHA-256 of every certificate allowed in extra_roots.pem.
EXTRA_ROOTS = {
    # GlobalSign Root CA (R1): top of Google's default chains (GTS Root R1
    # and R4 cross-signs).
    "ebd41040e4bb3ec742c9e381d31ef2a41a48b6685c96e7cef3c1df6cd4331c99",
}


def entry(cert: x509.Certificate) -> tuple[bytes, bytes]:
    name = cert.subject.public_bytes()
    key = cert.public_key().public_bytes(
        serialization.Encoding.DER, serialization.PublicFormat.SubjectPublicKeyInfo
    )
    return name, key


def read_bundle(path: Path) -> list[tuple[bytes, bytes]]:
    data = path.read_bytes()
    (count,) = struct.unpack(">H", data[:2])
    offset = 2
    entries = []
    for _ in range(count):
        name_len, key_len = struct.unpack(">HH", data[offset : offset + 4])
        offset += 4
        entries.append((data[offset : offset + name_len], data[offset + name_len : offset + name_len + key_len]))
        offset += name_len + key_len
    if offset != len(data):
        raise SystemExit(f"{path}: {len(data) - offset} bytes after the last certificate")
    return entries


def extra_entries() -> list[tuple[bytes, bytes]]:
    entries = []
    for cert in x509.load_pem_x509_certificates(EXTRA.read_bytes()):
        fingerprint = cert.fingerprint(hashes.SHA256()).hex()
        if fingerprint not in EXTRA_ROOTS:
            raise SystemExit(f"{EXTRA.name}: certificate {fingerprint} is not pinned in EXTRA_ROOTS")
        entries.append(entry(cert))
    return entries


def main() -> None:
    if len(sys.argv) > 1 and sys.argv[1] == "--keep-bundle":
        source = OUT
        entries = read_bundle(OUT)
    else:
        if len(sys.argv) > 1:
            source = Path(sys.argv[1])
        else:
            import certifi

            source = Path(certifi.where())
        entries = [entry(cert) for cert in x509.load_pem_x509_certificates(source.read_bytes())]
    for extra in extra_entries():
        if extra not in entries:
            entries.append(extra)
    # The core looks certificates up by binary search on the DER subject.
    entries.sort(key=lambda entry: entry[0])
    out = bytearray(struct.pack(">H", len(entries)))
    for name, key in entries:
        out += struct.pack(">HH", len(name), len(key)) + name + key
    OUT.parent.mkdir(parents=True, exist_ok=True)
    OUT.write_bytes(out)
    print(f"{OUT.relative_to(ROOT)}: {len(entries)} certificates, {len(out)} bytes")
    print(f"source: {source} + {EXTRA.relative_to(ROOT)}")


if __name__ == "__main__":
    main()
