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

Usage:
    pip install certifi cryptography
    python tools/gen_ca_bundle.py [path/to/cacert.pem]

Without an argument it uses certifi's copy of the Mozilla CA store.
"""
from __future__ import annotations

import struct
import sys
from pathlib import Path

from cryptography import x509
from cryptography.hazmat.primitives import serialization

ROOT = Path(__file__).resolve().parent.parent
OUT = ROOT / "data" / "cert" / "x509_crt_bundle.bin"


def main() -> None:
    if len(sys.argv) > 1:
        source = Path(sys.argv[1])
    else:
        import certifi

        source = Path(certifi.where())
    certs = x509.load_pem_x509_certificates(source.read_bytes())
    entries = []
    for cert in certs:
        name = cert.subject.public_bytes()
        key = cert.public_key().public_bytes(
            serialization.Encoding.DER, serialization.PublicFormat.SubjectPublicKeyInfo
        )
        entries.append((name, key))
    entries.sort(key=lambda entry: entry[0])
    out = bytearray(struct.pack(">H", len(entries)))
    for name, key in entries:
        out += struct.pack(">HH", len(name), len(key)) + name + key
    OUT.parent.mkdir(parents=True, exist_ok=True)
    OUT.write_bytes(out)
    print(f"{OUT.relative_to(ROOT)}: {len(entries)} certificates, {len(out)} bytes")
    print(f"source: {source}")


if __name__ == "__main__":
    main()
