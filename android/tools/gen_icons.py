"""Writes ui/Icons.kt from Lucide (npm pack lucide-static, unpacked):

    python android/tools/gen_icons.py package/icons
"""
import re
import sys
import xml.etree.ElementTree as ET
from pathlib import Path

OUT = Path(__file__).parents[1] / "app/src/main/kotlin/io/github/gianbello2007/tembed/ui/Icons.kt"


def f(v):
    return f"{v:.3f}".rstrip("0").rstrip(".")


def path(e):
    kind, a = e.tag.split("}")[-1], e.attrib
    n = lambda key, other=0.0: float(a.get(key, other))
    if kind == "path":
        # A path may begin with a relative "m", which means something else in
        # the middle of a longer one.
        return "M0 0" + a["d"]
    if kind in ("circle", "ellipse"):
        rx, ry = n("rx", a.get("r", 0)), n("ry", a.get("r", 0))
        arc = f"a{f(rx)} {f(ry)} 0 1 0 "
        return f"M{f(n('cx') - rx)} {f(n('cy'))}{arc}{f(2 * rx)} 0{arc}{f(-2 * rx)} 0"
    if kind == "line":
        return f"M{a['x1']} {a['y1']}L{a['x2']} {a['y2']}"
    if kind in ("polyline", "polygon"):
        return "M" + a["points"] + ("z" if kind == "polygon" else "")
    if kind == "rect":
        w, h, r = n("width"), n("height"), n("rx")
        arc = f"a{f(r)} {f(r)} 0 0 1 "
        return (
            f"M{f(n('x') + r)} {f(n('y'))}h{f(w - 2 * r)}{arc}{f(r)} {f(r)}v{f(h - 2 * r)}{arc}{f(-r)} {f(r)}"
            f"h{f(2 * r - w)}{arc}{f(-r)} {f(-r)}v{f(2 * r - h)}{arc}{f(r)} {f(-r)}z"
        )
    raise SystemExit(f"forma desconhecida: {kind}")


NAMES = {
    "Device": "smartphone", "Cpu": "cpu", "Remote": "gamepad-2", "Folder": "folder", "FolderPlus": "folder-plus",
    "File": "file", "FileText": "file-text", "FileCode": "file-code", "FileImage": "file-image", "FileAudio": "file-audio",
    "Upload": "upload", "Download": "download", "Battery": "battery-medium", "Charging": "battery-charging",
    "Wifi": "wifi", "WifiOff": "wifi-off", "Card": "hard-drive", "Left": "chevron-left", "Right": "chevron-right",
    "Back": "arrow-left", "More": "ellipsis-vertical", "Camera": "camera", "Close": "x", "Check": "check",
    "Pencil": "pencil", "Trash": "trash-2", "Bluetooth": "bluetooth", "Send": "send-horizontal", "Clock": "clock",
    "Share": "share-2", "Alert": "circle-alert",
}
folder = Path(sys.argv[1])
lines = [
    f'    val {name} by lazy {{ icon("{" ".join(path(e) for e in ET.parse(folder / f"{file}.svg").getroot())}") }}'
    for name, file in NAMES.items()
]
text = OUT.read_text()
head = text[: re.search(r"^    val ", text, re.M).start()]
OUT.write_text(head + "\n".join(lines) + "\n}\n")
