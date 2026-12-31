#!/usr/bin/env python3
"""Put the kit together from a Switch build.

    make -C port/switch
    python3 tools/package_kit.py --out dist/ReccaNX-kit [--program "Make ReccaNX.exe"] [--zig DIR]

--program is the compiled kit/ and --zig the unpacked Zig release, both for the same system:
Windows, Linux or macOS.
"""
from __future__ import annotations

import argparse
import hashlib
import shutil
import subprocess
from pathlib import Path

ROOT = Path(__file__).resolve().parents[1]
AREA = "recca_game_run"
TEXT = "recca_game_text"  # what the port knows about the game
FOR_GAME = ("_ZNK5recca7Machine4peekEt", "_ZN5recca7Machine3brkEt",
            "_ZN5recca7Machine15leave_interruptEv", "_ZN5recca7Machine17stop_or_interruptEv",
            "_ZN5recca7Machine13advance_linesEv", "_ZN5recca7Machine7read_ioEt",
            "_ZN5recca7Machine8write_ioEth", "_ZN5recca19trap_unknown_targetEhtt")


def base_info(nro: bytes, elf: Path) -> str:
    listing = subprocess.run(["aarch64-none-elf-nm", "-S", str(elf)], check=True,
                             capture_output=True, text=True).stdout
    symbols = {parts[-1]: parts for parts in map(str.split, listing.splitlines())}
    address, size = (int(text, 16) for text in symbols[AREA][:2])
    if nro[address + 8:address + 26] != b"RECCA NX GAME AREA" or any(nro[address + 26:address + size]):
        raise SystemExit("the reserved area is not where it should be, or not empty")
    text, text_size = (int(number, 16) for number in symbols[TEXT][:2])
    if not nro[text:text + text_size].startswith(b"RECCA GAME TEXT\0"):
        raise SystemExit("the place for the text about the game is not where it should be")
    lines = [f"nro {hashlib.sha256(nro).hexdigest()}", f"area {address:x} {size:x}",
             f"text {text:x} {text_size:x}"]
    lines += [f"symbol {name} {symbols[name][0]}" for name in FOR_GAME]
    return "\n".join(lines) + "\n"


def main() -> None:
    parser = argparse.ArgumentParser(description=__doc__,
                                     formatter_class=argparse.RawDescriptionHelpFormatter)
    parser.add_argument("--out", type=Path, required=True)
    parser.add_argument("--program", type=Path)
    parser.add_argument("--zig", type=Path)
    args = parser.parse_args()
    if args.out.exists():
        raise SystemExit(f"{args.out} exists already")
    layout = "runtime/machine_layout.hpp"  # the kit compiles the game with its own copy
    if (ROOT / "port" / layout).read_text() != (ROOT / "kit/include" / layout).read_text():
        raise SystemExit(f"copy port/{layout} to kit/include/{layout}, or the game will not start")
    files = args.out / "files"
    files.mkdir(parents=True)
    build = ROOT / "port/switch"
    nro = (build / "recca.nro").read_bytes()
    (files / "recca_base.nro").write_bytes(nro)
    (files / "recca_base.txt").write_text(base_info(nro, build / "recca.elf"), newline="\n")
    shutil.copy(ROOT / "kit/addresses.txt", files)
    shutil.copytree(ROOT / "kit/include", files / "include")
    card = files / "for the card"
    shutil.copytree(ROOT / "palettes", card / "palettes")
    shutil.copy(ROOT / "docs/PLAYER.md", card / "README.md")
    shutil.copytree(ROOT / "licenses", args.out / "licenses")
    shutil.copytree(ROOT / "licenses", card / "licenses")
    shutil.copy(ROOT / "LICENSE", args.out / "LICENSE.txt")
    shutil.copy(ROOT / "LICENSE", card / "licenses/Recca-NX-GPL-3.0.txt")
    shutil.copy(ROOT / "docs/KIT.txt", args.out / "READ ME FIRST.txt")
    if args.program:
        shutil.copy(args.program, args.out)
    if args.zig:  # C++ without a library needs the program and one file of its library
        zig = args.out / "zig"
        (zig / "lib/std").mkdir(parents=True)
        program = "zig.exe" if (args.zig / "zig.exe").exists() else "zig"
        shutil.copy(args.zig / program, zig)  # keeps the permission to run it
        shutil.copy(args.zig / "LICENSE", zig)
        shutil.copy(args.zig / "lib/std/std.zig", zig / "lib/std")


if __name__ == "__main__":
    main()
