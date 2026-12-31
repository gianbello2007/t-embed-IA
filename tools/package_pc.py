#!/usr/bin/env python3
"""Monta webflasher/tools/t-embed-pc.zip, o download do T-Embed PC."""

import zipfile
from pathlib import Path

ROOT = Path(__file__).resolve().parent.parent
OUT = ROOT / "webflasher" / "tools" / "t-embed-pc.zip"


def windows_text(path: Path, bom: bool) -> bytes:
    """CRLF; e BOM onde o Windows PowerShell 5.1 e o Bloco de Notas precisam."""
    text = path.read_text(encoding="utf-8-sig").replace("\r\n", "\n").replace("\n", "\r\n")
    return text.encode("utf-8-sig" if bom else "ascii")


def main() -> None:
    pc = ROOT / "pc"
    OUT.parent.mkdir(parents=True, exist_ok=True)
    with zipfile.ZipFile(OUT, "w", zipfile.ZIP_DEFLATED) as package:
        package.writestr("T-Embed PC/Instalar.bat", windows_text(pc / "Instalar.bat", bom=False))
        package.writestr("T-Embed PC/instalar.ps1", windows_text(pc / "instalar.ps1", bom=True))
        package.writestr("T-Embed PC/LEIA-ME.txt", windows_text(pc / "LEIA-ME.txt", bom=True))
        app = [pc / "iniciar.pyw", pc / "requirements.txt", ROOT / "tools" / "tembed_receiver.py"]
        for path in app:
            package.write(path, f"T-Embed PC/app/{path.name}")
        for path in sorted((pc / "tembed_pc").glob("*.py")):
            package.write(path, f"T-Embed PC/app/tembed_pc/{path.name}")
    print(f"{OUT.relative_to(ROOT)}: {OUT.stat().st_size} bytes")


if __name__ == "__main__":
    main()
