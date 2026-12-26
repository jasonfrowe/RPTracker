#!/usr/bin/env python3
"""Makes VGMs (YM3812) of RPTracker songs.

  tools/rpt2vgm.py music/DEMO.RPT             makes music/DEMO.vgm, which loops
  tools/rpt2vgm.py *.RPT -o DIR               several, into a folder
  tools/rpt2vgm.py SONG.RPT --once            no loop: the last notes ring out

It's the tracker's own export, Ctrl+E, run in the emulator: build the tracker first.
Only the Python standard library is needed."""

import argparse
import struct
import subprocess
import sys
import tempfile
from pathlib import Path

BUILD = Path(__file__).resolve().parent.parent / "build/llvm-mos/release/RPTracker"
FRAME = 735           # Samples at 44100 Hz, 60 frames a second
LONGEST = 36000       # Frames: MAX_FRAMES in src/export.c
TAIL = 120            # Frames for the last notes, with --once


def u32(data, at):
    return struct.unpack_from("<I", data, at)[0]


def export(song, build=BUILD):
    """What Ctrl+E writes for an RPT's bytes"""
    if song[:4] == b"RPT1":
        raise ValueError("an RPT1: convert it with tools/convert_rpt12.py first")
    if song[:3] != b"RPT":
        raise ValueError("not an RPT")
    rom, emu = build / "RPTracker.rp6502", build / "rp6502-emu"
    if not rom.exists() or not emu.exists():
        raise ValueError(f"no tracker in {build}: build it first (see README.md)")
    with tempfile.TemporaryDirectory() as tmp:
        tmp = Path(tmp)
        (tmp / "SONG.RPT").write_bytes(song)
        (tmp / "script").write_text("run 60\npress lctrl\nrun 2\npress e\nwait is_exporting 1 60\nwait is_exporting 0 60000\nrun 5\n")
        r = subprocess.run([emu, rom, "--mute", "--script", "script", "--save-file", "sav", "--", "SONG.RPT"],
                           cwd=tmp, capture_output=True, text=True, timeout=300)
        out = tmp / "SONG.VGM"
        if not out.exists():     # It would have another name if the song hadn't loaded
            raise ValueError("the tracker can't load it")
        if r.returncode:
            raise ValueError(f"the emulator stopped: {(r.stderr or r.stdout).strip()}")
        return out.read_bytes()


def last_writes(data):
    """Where the writes after the last wait begin"""
    at = last = 0x34 + u32(data, 0x34)
    while data[at] != 0x66:
        wait = data[at] != 0x5A
        at += 1 if data[at] == 0x62 else 3
        if wait:
            last = at
    return last


def gd3(title, author):
    text = [title, "", "", "", "Picocomputer 6502", "", author, "", "", "RPTracker", ""]
    body = "".join(t + "\0" for t in text).encode("utf-16-le")
    return b"Gd3 " + struct.pack("<II", 0x100, len(body)) + body


def finish(data, once=False, title="", author=""):
    """With its title, and without its loop"""
    body = bytearray(data[:0x14 + u32(data, 0x14)])
    if once:
        # The keys go up, but what follows that would cut the notes short
        at = last_writes(data)
        while body[at] == 0x5A and 0xB0 <= body[at + 1] <= 0xB8:
            at += 3
        body[at:] = struct.pack("<BH", 0x61, TAIL // 2 * FRAME) * 2 + b"\x66"
        struct.pack_into("<III", body, 0x18, u32(data, 0x18) + TAIL * FRAME, 0, 0)
    struct.pack_into("<I", body, 0x14, len(body) - 0x14)
    body += gd3(title, author)
    struct.pack_into("<I", body, 0x04, len(body) - 0x04)
    return bytes(body)


def main():
    p = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    p.add_argument("songs", nargs="+", type=Path, help=".RPT")
    p.add_argument("-o", "--out", type=Path, help="a .vgm, or a folder (default: beside the song)")
    p.add_argument("--once", action="store_true", help="don't loop")
    p.add_argument("--title", help="default: the file's name")
    p.add_argument("--author", default="")
    a = p.parse_args()

    to_file = a.out and a.out.suffix.lower() == ".vgm"
    if to_file and len(a.songs) > 1:
        p.error("several songs need a folder")
    bad = 0
    for song in a.songs:
        try:
            made = finish(export(song.read_bytes()), a.once, a.title or song.stem, a.author)
            out = a.out if to_file else (a.out or song.parent) / f"{song.stem}.vgm"
            out.parent.mkdir(parents=True, exist_ok=True)
            out.write_bytes(made)
        except (OSError, ValueError, subprocess.SubprocessError) as e:
            print(f"{song}: {e}", file=sys.stderr)
            bad = 1
            continue
        length = u32(made, 0x18) // FRAME
        print(f"{out}: {length // 3600}:{length / 60 % 60:04.1f}, {len(made)} bytes")
        if length >= LONGEST:
            print(f"{song}: cut off at 10 minutes, the longest the tracker exports", file=sys.stderr)
    return bad


if __name__ == "__main__":
    sys.exit(main())
