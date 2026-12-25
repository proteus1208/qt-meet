"""Bundle original Noto artwork without modifying PNGs. See README.md."""
import argparse
import json
import os
from pathlib import Path
import re
import subprocess
from tempfile import TemporaryDirectory
import zipfile

HERE = Path(__file__).resolve().parent
ROOT = "noto-emoji-2.051/"
CATALOG = HERE.parent / "qml/components/EmojiData.js"


def artwork(archive, glyph):
    codes = [ord(char) for char in glyph if ord(char) != 0xfe0f]
    if len(codes) == 2 and all(0x1f1e6 <= c <= 0x1f1ff for c in codes):
        region = "".join(chr(c - 0x1f1e6 + 65) for c in codes)
    elif codes[0] == 0x1f3f4 and codes[-1] == 0xe007f:
        tag = "".join(chr(c - 0xe0000) for c in codes[1:-1]).upper()
        region = tag[:2] + "-" + tag[2:]
    else:
        key = "_".join(f"{c:04x}" for c in codes)
        return archive.read(ROOT + "png/128/emoji_u" + key + ".png")
    # A few region files in the upstream ZIP are symbolic links to other flags.
    flags = ROOT + "third_party/region-flags/png/"
    data = archive.read(flags + region + ".png")
    if re.fullmatch(rb"[A-Z]{2}[.]png", data):
        return archive.read(flags + data.decode("ascii"))
    return data


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("zip", type=Path)
    parser.add_argument("--rcc", default="rcc")
    args = parser.parse_args()
    with zipfile.ZipFile(args.zip) as source, TemporaryDirectory() as work:
        root = Path(work)
        entries = []
        for line in CATALOG.read_text(encoding="utf-8").splitlines():
            if not line.startswith('["'):
                continue
            glyph, _, x, y, _ = json.loads(line.rstrip(","))
            name = f"{x}-{y}.png"
            data = artwork(source, glyph)
            if not data.startswith(bytes.fromhex("89504e470d0a1a0a")):
                raise ValueError(f"Missing PNG for {glyph}")
            path = root / name
            if path.exists():
                raise ValueError(f"Duplicate catalog coordinate {name}")
            path.write_bytes(data)
            # RCC includes modification times. Use a constant for reproducible output.
            os.utime(path,(1704067200,1704067200))
            entries.append(f"<file>{name}</file>")
        if not entries:
            raise ValueError("Empty catalog")
        (root / "tiles.qrc").write_text('<RCC><qresource prefix="/emoji/tiles">' +
                                        ''.join(entries) + '</qresource></RCC>', encoding="utf-8")
        subprocess.run([args.rcc, "--binary", "--no-compress", "--format-version", "2",
                        "tiles.qrc", "-o", "noto128.rcc"], cwd=root, check=True)
        (HERE / "noto128.rcc").write_bytes((root / "noto128.rcc").read_bytes())
        print(f"Packed {len(entries)} original PNGs")


if __name__ == "__main__":
    main()
