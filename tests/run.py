#!/usr/bin/env python3
"""Runs the tests in the emulator: about half a minute.

  tests/run.py              everything
  tests/run.py cut echo     some; --list names them
  tests/run.py --out DIR    keeps the songs, scripts and screenshots there

A test writes a song, plays it, and looks at every frame: what each voice has struck, and what the OPL2's registers hold."""

import argparse
import re
import struct
import subprocess
import sys
import tempfile
import time
from concurrent.futures import ThreadPoolExecutor
from pathlib import Path

ROOT = Path(__file__).resolve().parent.parent
BUILD = ROOT / "build/llvm-mos/release/RPTracker"
sys.path.insert(0, str(ROOT / "tools"))
import rpt2vgm  # noqa: E402

ROM, EMU = BUILD / "RPTracker.rp6502", BUILD / "rp6502-emu"

# Offsets in Voice (src/effects.h) and SequencerState (src/sequencer.h)
NOTE, SOUND, INST, VOL, DETUNE, STRIKES = 0, 1, 2, 4, 5, 6
SEQ_BPM = 2
SEQ_PLAYING, SEQ_ROW, SEQ_ORDER, SEQ_PATTERN = 0, 5, 6, 7
CAR = [0x03, 0x04, 0x05, 0x0B, 0x0C, 0x0D, 0x13, 0x14, 0x15]
C4 = 60
LEAD = 0x50  # An instrument that sustains


class Song:
    def __init__(self, bpm=150, order=(0,)):
        self.bpm, self.order, self.cells = bpm, list(order), bytearray(0xB400)

    def put(self, row, ch=0, note=0, effect=0, vol=0x3F, inst=LEAD, pat=0):
        at = pat * 1440 + row * 45 + ch * 5
        self.cells[at:at + 5] = struct.pack("<BBBH", note, inst if note else 0, vol if note else 0, effect)
        return self

    def bytes(self, version=4):
        head = b"RPT%d" % version + struct.pack("<BBH", 4, 0x3F, len(self.order))
        if version > 2:
            head += struct.pack("<H", self.bpm)
        if version > 3:
            head += b"\x01\x4B\xF1\x50\x00\x01\x00\xD2\x76\x00\x06" * 256
        return head + bytes(self.cells) + bytes(self.order).ljust(256, b"\0")


class Frame:
    def __init__(self, seq, voices, regs):
        self.playing, self.row, self.order, self.pattern = seq[SEQ_PLAYING], seq[SEQ_ROW], seq[SEQ_ORDER], seq[SEQ_PATTERN]
        size = len(voices) // 9
        self.voice = [voices[i * size:i * size + size] for i in range(9)]
        self.regs = regs

    def strikes(self, ch=0): return self.voice[ch][STRIKES]
    def sound(self, ch=0): return self.voice[ch][SOUND]
    def key(self, ch=0): return bool(self.regs[0xB0 + ch] & 0x20)
    def level(self, ch=0): return 63 - (self.regs[0x40 + CAR[ch]] & 63)
    def pitch(self, ch=0):
        b = self.regs[0xB0 + ch]
        return (self.regs[0xA0 + ch] | (b & 3) << 8) << (b >> 2 & 7)


class Tracker:
    """An emulator script, for a folder of its own"""

    def __init__(self, out, name):
        self.dir = Path(out).resolve() / name
        self.dir.mkdir(parents=True, exist_ok=True)
        self.s, self.args = ["seed 3"], []

    def __call__(self, *lines):
        self.s += lines
        return self

    def song(self, song, version=4):
        (self.dir / "TEST.RPT").write_bytes(song if isinstance(song, bytes) else song.bytes(version))
        self.args = ["--", "TEST.RPT"]
        return self("run 60")

    def tap(self, *keys, then=4):
        for k in keys:
            self(f"press {k}", "run 2")
        for k in reversed(keys):
            self(f"release {k}")
        return self(f"run {then}")

    def play(self, song_mode=False):
        if song_mode:
            self.tap("f8", then=10)
        return self("press enter")

    def watch(self, frames):
        for _ in range(frames):
            self("run 1", "dump seq 8", "dump voices sizeof(voices)", "dump xram:$FE00 256")
        return self

    def get(self, what, n=1):
        return self(f"dump {what} {n}")

    def shot(self, name):
        return self(f'shot "{self.dir}/{name}.png"')

    def run(self):
        """Every dump, as bytes"""
        path = self.dir / "script.txt"
        # Something to tell one dump from the next, as long ones take several lines
        out, n = [], 0
        for line in self.s:
            out.append(line)
        path.write_text("\n".join(out) + "\n")
        r = subprocess.run([EMU, ROM, "--mute", "--script", path, "--save-file", self.dir / "test.sav", *self.args],
                           capture_output=True, text=True, timeout=100, cwd=self.dir)
        assert r.returncode == 0, (r.stderr or r.stdout).strip()[-400:]
        return r.stdout

    def frames(self):
        data = bytes.fromhex("".join(l for l in self.run().splitlines() if re.fullmatch(r"([0-9A-F]{2} ?)+", l.strip())))
        n = sum(l.startswith("dump seq 8") for l in self.s)
        size = len(data) // n
        assert size * n == len(data) and size > 8 + 256
        return [Frame(d[:8], d[8:-256], d[-256:]) for d in (data[i * size:i * size + size] for i in range(n))]


def played(t, song, frames, song_mode=False):
    """Frame 0 is the one that strikes the first row"""
    f = t.song(song).play(song_mode).watch(frames + 6).frames()
    first = next(i for i, x in enumerate(f) if x.playing and x.row == 0 and any(v[STRIKES] for v in x.voice))
    return f[first:][:frames]


def hits(f, ch=0):
    """The frames at which a voice was struck"""
    return [0] + [i for i in range(1, len(f)) if f[i].strikes(ch) != f[i - 1].strikes(ch)]


def due(bpm, *ticks):
    """The frame a tick falls in"""
    return [-(-t * 150 // bpm) for t in ticks]


def on_time(got, want, least):
    """A look falls in the middle of a full row, so a strike may be seen a frame late: but only that, however long it goes on"""
    if got[1] == 1:
        got = got[1:]
    late = [g - w for g, w in zip(got, want)]
    assert set(late) <= {0, 1} and len(got) >= least, f"{len(got)} strikes, late by {late}"


def semitones(a, b):
    import math
    return 12 * math.log2(b / a)


# ---- The clock

def clock(bpm):
    def test(t):
        """Every row on its frame through three changes of page, and nothing drifts"""
        s = Song(bpm, [0, 1, 2, 3])
        for p in range(4):
            for r in range(32):
                for ch in range(9):
                    s.put(r, ch, C4 + ch, pat=p, effect=0x1207 if ch == 8 else 0)
        n = due(bpm, 6 * 110)[0]
        f = played(t, s, n, True)
        want = due(bpm, *(6 * r for r in range(110)))
        for ch in (0, 7):
            on_time(hits(f, ch), want, 109)
    return test


def busy(t):
    """The same while keys are redrawing all of the screen"""
    s = Song(150, [0, 1])
    for p in range(2):
        for r in range(32):
            for ch in range(9):
                s.put(r, ch, C4 + ch, pat=p, effect=0x8440)
    t.song(s).play(True)
    t.s += ["wait seq+%d 2 60" % SEQ_ROW]
    for i in range(300):
        if i % 10 == 0: t("release slash f3", "press " + ("slash" if i % 20 else "f3"))
        t.watch(1)
    got = hits(t.frames())[1:]
    on_time([g - got[0] for g in got], range(0, 600, 6), 46)


# ---- Effects

def arp(bpm):
    def test(t):
        s = Song(bpm).put(0, note=C4, effect=0x1202)  # Major, every 3 ticks
        f = played(t, s, due(bpm, 60)[0])
        want = due(bpm, *range(0, 60, 3))
        assert hits(f) == want, hits(f)
        assert [f[i].sound() - C4 for i in want[:6]] == [0, 4, 7, 12, 0, 4]
    return test


def strum(t):
    f = played(t, Song().put(0, note=C4, effect=0x1C00), 14)
    assert [x.sound() - C4 for x in f] == [0, 4, 7, 12, 16, 19] * 2 + [0, 4], [x.sound() for x in f]


def cut(t):
    """Notes in a row with the same cut are all cut"""
    s = Song()
    for r in range(0, 8, 2):
        s.put(r, note=C4, effect=0x5003)
    f = played(t, s, 48)
    for i, x in enumerate(f):
        assert x.key() == (i % 12 < 3), f"frame {i}"


def cut_arp(t):
    """A cut stops an arpeggio for good"""
    f = played(t, Song().put(0, note=C4, effect=0x1201).put(2, effect=0x5002), 40)
    assert f[13].key() and not any(x.key() for x in f[14:])


def echo(bpm):
    def test(t):
        s = Song(bpm).put(0, note=C4, effect=0x6F47)
        f = played(t, s, due(bpm, 40)[0])
        want = due(bpm, *range(0, 33, 4))
        got = hits(f)
        assert got == want, got
        assert [f[i].level() for i in got] == [63, 63, 55, 47, 39, 31, 23, 15, 7]
        assert [f[i].sound() - C4 for i in got[:3]] == [0, 7, 7]
    return test


def echo_again(t):
    """The echo is of the note it's with"""
    f = played(t, Song().put(0, note=C4, effect=0x6F40).put(4, note=C4 + 5, effect=0x6F40), 40)
    assert hits(f)[6:9] == [24, 28, 32] and f[28].sound() == C4 + 5 and f[28].level() == 63, hits(f)


def retrigger(t):
    s = Song(200)
    for r in range(0, 16, 4):
        s.put(r, note=C4 + r, effect=0x7003)
    f = played(t, s, due(200, 96)[0])
    assert hits(f) == due(200, *range(0, 96, 3)), hits(f)
    assert all(f[due(200, 24 * i + 3)[0]].sound() == C4 + 4 * i for i in range(4))


def portamento(t):
    f = played(t, Song().put(0, note=C4, effect=0x2225).put(4, note=C4, effect=0x2225), 48)
    want = [C4 + min(i % 24 // 2, 5) for i in range(48)]
    assert [x.sound() for x in f] == want, [x.sound() for x in f]
    assert hits(f) == [0, 24] and all(x.key() for x in f)


def slide(t):
    """On an empty row it starts from the volume that's there, and stays where it ends"""
    f = played(t, Song().put(0, note=C4).put(2, effect=0x3180), 60)
    v = [x.level() for x in f]
    assert v[:12] == [63] * 12 and v[14] > 50 and v == sorted(v, reverse=True) and v[-1] == 0, v


def slide_tempo(t):
    """At speed 4 all of the volume takes 8 rows, whatever the tempo"""
    for bpm in (100, 240):
        u = Tracker(t.dir, str(bpm))
        f = played(u, Song(bpm).put(0, note=C4, effect=0x3140), due(bpm, 54)[0])
        end = next(i for i, x in enumerate(f) if x.level() == 0)
        assert abs(end * bpm / 900 - 8) < .5, (bpm, end * bpm / 900)


def vibrato(wave):
    def test(t):
        """D=8 is a semitone either way, of whichever note is playing"""
        s = Song()
        for r, n in ((0, C4), (12, C4 + 11)):
            s.put(r, note=n, effect=0x4480 + wave)
        f = played(t, s, 144)
        for start, n in ((0, 0), (72, 11)):
            p = [semitones(345 << 4, x.pitch()) - n for x in f[start:start + 72]]
            assert .9 < max(p) < 1.1 and -1.1 < min(p) < -.9, (max(p), min(p))
            if wave < 2:
                assert abs(p[0]) < .2 and max(abs(b - a) for a, b in zip(p, p[1:])) < .25, f"it jumps: {[round(x, 2) for x in p]}"
        assert hits(f) == [0, 72]
    return test


def vibrato_off(t):
    """Vibrato doesn't bring a note back"""
    f = played(t, Song().put(0, note=C4, effect=0x4480).put(2, note=255), 30)
    assert f[11].key() and not any(x.key() for x in f[12:])


def tremolo(t):
    f = played(t, Song().put(0, note=C4, vol=0x20).put(1, effect=0x8440), 80)
    v = [x.level() for x in f]
    assert v[:6] == [32] * 6 and 38 <= max(v) <= 40 and 24 <= min(v) <= 26, v


def fine(t):
    """Notes in a row with the same detune are all detuned"""
    s = Song()
    for r in range(4):
        s.put(r, note=C4, effect=0x9020 if r < 3 else 0)
    f = played(t, s, 24)
    p = [round(semitones(345 << 4, f[i].pitch()), 1) for i in (1, 7, 13, 19)]
    assert p == [1, 1, 1, 0], p


def generator(t):
    f = played(t, Song().put(0, note=C4, effect=0xA373), 192)
    assert hits(f) == list(range(0, 192, 6)), hits(f)
    up = [f[i].sound() - C4 for i in hits(f)]
    assert set(up) <= {0, 2, 4, 7, 9, 12, 14, 16} and len(set(up)) >= 5, up


def stop(t):
    f = played(t, Song().put(0, note=C4, effect=0x1202).put(2, effect=0xF000), 40)
    assert hits(f) == [0, 3, 6, 9] and f[-1].key(), hits(f)


def layers(t):
    """The README's: an arpeggio goes on while it fades"""
    f = played(t, Song().put(0, note=C4, effect=0x1203).put(4, effect=0x3140), 90)
    assert hits(f)[:14] == list(range(0, 84, 6)) and f[80].level() < 10 < f[30].level(), (hits(f), f[80].level())


# ---- Songs and files

def demo(name, length, order):
    def test(t):
        """The songs that come with it, which are RPT2s cut short"""
        t.song((ROOT / f"music/{name}.RPT").read_bytes()).tap("slash")
        out = t.shot("song").get("song_length", 2).get("xram:$B400", 12).run().split()
        assert [int(x, 16) for x in out[:2 + len(order)]] == [length, 0] + order, out
    return test


def save_load(t):
    """What's saved is what was loaded, and the music goes on meanwhile"""
    s = Song(133, [3, 1, 2])
    for r in range(32):
        s.put(r, 0, C4 + r % 12, 0x1207, pat=3).put(r, 8, 40, pat=31)
    t.song(s).play(True)("run 30", "release enter").tap("lctrl", "s", then=4)
    for _ in "TEST.RPT":
        t.tap("backspace")
    t.tap("a").tap("0x37").tap("r").shot("dialog")
    t("press enter").watch(60)
    got = hits(t.frames())[1:]
    assert (t.dir / "A.R").read_bytes() == s.bytes()
    gaps = [b - a for a, b in zip(got, got[1:])]
    assert set(gaps) <= {6, 7}, gaps


def not_a_song(t):
    s = Song().bytes()
    for bad in (b"", b"RPT4", b"RPT9" + s[4:], s[:5000], b"hello" * 9000):
        u = Tracker(t.dir, str(len(bad)) + bad[:4].decode())
        out = u.song(bad).get("song_length", 2).run().split()
        assert out == ["01", "00"], out


def export(t):
    """Ctrl+E: every note on its frame, once with one pattern and once with two, and then the tracker still plays"""
    for order in ([0], [0, 1]):
        u = Tracker(t.dir, str(len(order)))
        s = Song(150, order)
        for p in range(2):
            for r in range(32):
                s.put(r, 0, C4 + r % 5, pat=p)
        u.song(s).tap("lctrl", "e", then=400)("press enter").watch(20)
        f = u.frames()
        data = (u.dir / "TEST.VGM").read_bytes()
        got, start, end, _ = vgm_frames(data)
        length = 192 * len(order)
        assert len(got) == length and start == 0 and end == bytes([0, 0x20]) + bytes(254), (len(got), start)
        want = [345, 365, 387, 410, 435]
        assert all((x[0xA0] | (x[0xB0] & 3) << 8) == want[i // 6 % 32 % 5] and x[0xB0] & 0x20 for i, x in enumerate(got))
        tag = data[0x14 + rpt2vgm.u32(data, 0x14):]
        assert rpt2vgm.u32(data, 4) == len(data) - 4 and tag == rpt2vgm.gd3("TEST", ""), tag
        # On a chip that's been set up
        assert f[-1].key() and f[-1].regs[1] == 0x20 and f[-1].regs[0x60] == 0xF1, f[-1].regs.hex()


def vgm_frames(data):
    """The registers after each frame of a VGM, and its loop's first frame"""
    at, loop = 0x34 + struct.unpack_from("<I", data, 0x34)[0], struct.unpack_from("<I", data, 0x1C)[0]
    regs, out, start, most, n = bytearray(256), [], None, 0, 0
    while True:
        if loop and at == 0x1C + loop:
            start = len(out)
        c = data[at]
        if c == 0x5A:
            regs[data[at + 1]] = data[at + 2]
            at, n = at + 3, n + 1
        elif c in (0x61, 0x62):
            samples = 735 if c == 0x62 else data[at + 1] | data[at + 2] << 8
            assert samples % 735 == 0, samples
            out += [bytes(regs)] * (samples // 735)
            at, most, n = at + (1 if c == 0x62 else 3), max(most, n), 0
        else:
            assert c == 0x66, hex(c)
            return out, start, bytes(regs), max(most, n)


def vgm(t):
    """A VGM has in every frame what the tracker's chip has when it plays"""
    s = Song(133, [0, 1])
    for r, e in ((0, 0x1202), (4, 0x4480), (10, 0x8640), (14, 0x3140), (22, 0x6F40), (28, 0x5003)):
        s.put(r, note=C4 + r, effect=e, inst=r).put(r, note=C4, effect=e, pat=1)
    live = played(t, s, 420, True)
    made = rpt2vgm.export(s.bytes(), BUILD)
    length = rpt2vgm.u32(made, 0x18) // 735
    got, start, end, most = vgm_frames(made)
    assert length == len(got) == due(133, 6 * 64)[0] and start == 0, (length, len(got), start)
    regs = [0x20, 0x23, 0x40, 0x43, 0x60, 0x63, 0x80, 0x83, 0xA0, 0xB0, 0xC0]
    off = [(i, reg) for i, (a, b) in enumerate(zip(live, got)) for reg in regs if a.regs[reg] != b[reg]]
    # A look may fall between a note and its vibrato, on the frame of a row
    rows = set(due(133, *(6 * r for r in range(64))))
    assert len(off) <= 8 and all(i in rows and reg in (0xA0, 0xB0) for i, reg in off), off
    assert end == bytes([0, 0x20]) + bytes(254) and most <= 127, "the loop starts from a chip that's been reset"
    assert rpt2vgm.u32(made, 0x20) == length * 735
    once, _, end, _ = vgm_frames(rpt2vgm.finish(made, once=True))
    assert len(once) == length + 120 and not any(end[0xB0 + c] & 0x20 for c in range(9)) and end[0x80]


def keyboard(t):
    """Recording steps on; the grid shows it"""
    t.song(Song()).tap("space")
    for k in "zxc":
        t.tap(k)
    t.tap("grave").shot("grid")
    out = t.get("xram:0", 5).get("xram:45", 5).get("xram:90", 5).get("xram:135", 5).get("cur_row").run().split()
    assert [out[i] for i in (0, 5, 10, 15)] == ["3C", "3E", "40", "FF"] and out[20] == "04", out


def transpose(t):
    s = Song().put(3, note=C4).put(9, note=C4 + 2).put(9, 1, note=C4)
    out = t.song(s).tap("space").tap("lalt", "equal").get("xram:135").get("xram:405").get("xram:410").run().split()
    assert out == ["3D", "3F", "3C"], out


def follow(t):
    """Without it, another pattern can be edited while the song plays"""
    s = Song(240, [0, 1, 2])
    for p in range(3):
        for r in range(32):
            s.put(r, 0, C4 + p, pat=p)
    t.song(s).tap("f6").play(True)("run 20", "release enter").tap("f10").tap("f10").tap("f10")
    f = t.get("cur_pattern").s and t.shot("early")("run 200").get("cur_pattern").get(f"seq+{SEQ_PATTERN}").shot("late").run().split()
    assert f == ["03", "03", "01"], f


def cells(out, n=0):
    """The nth pattern that was dumped, as {(row, channel): (note, instrument, volume, effect)}, without the empty ones"""
    data = bytes.fromhex("".join(l for l in out.splitlines() if re.fullmatch(r"([0-9A-F]{2} ?)+", l.strip())))[n * 1440:][:1440]
    all_ = {(i // 9, i % 9): struct.unpack_from("<BBBH", data, i * 5) for i in range(288)}
    return {k: v for k, v in all_.items() if any(v)}


def select(t, down, right):
    t("press lshift")
    for k in ["down"] * down + ["right"] * right:
        t.tap(k)
    return t("release lshift", "run 2")


def scale():
    s = Song()
    for r in range(4):
        for ch in range(3):
            s.put(r, ch, C4 + r * 3 + ch, effect=0x1000 + r)
    return s


def undo(t):
    """Each kind of edit goes back, and forward, by itself"""
    t.song(scale()).tap("space").get("xram:0", 1440)
    t.tap("x").tap("delete").tap("equal").tap("equal")       # A note at 0, row 1 cleared, two nudges of nothing
    t.tap("down").tap("equal").tap("equal")                  # Two nudges of row 2: one step
    t.get("xram:0", 1440)
    for _ in range(3):
        t.tap("lctrl", "z").get("xram:0", 1440)
    t.tap("lctrl", "z").get("xram:0", 1440)                  # No more
    for _ in range(3):
        t.tap("lctrl", "y")
    out = t.get("xram:0", 1440).run()
    start, full, one, two, three, four, again = (cells(out, i) for i in range(7))
    assert full[0, 0][0] != start[0, 0][0] and (1, 0) not in full and full[2, 0][0] == start[2, 0][0] + 2, full
    assert one == {**full, (2, 0): start[2, 0]} and two == {**one, (1, 0): start[1, 0]}
    assert three == four == start and again == full


def undo_noop(t):
    """An edit that changes nothing doesn't join the next to an older step"""
    s = Song().put(0, note=C4).put(1, note=C4)
    t.song(s).tap("space").tap("down").tap("delete").tap("up")
    t.tap("lshift", "0x30").tap("lshift", "0x2f")           # It's as loud as can be; then softer
    out = t.get("xram:0", 1440).tap("lctrl", "z").get("xram:0", 1440).run()
    assert cells(out) == {(0, 0): (C4, LEAD, 62, 0)} and cells(out, 1) == {(0, 0): (C4, LEAD, 63, 0)}, (cells(out), cells(out, 1))


def undo_order(t):
    """The order list and the song's length"""
    t.song(Song(150, [0, 1, 2])).tap("lshift", "f12").tap("lalt", "f12").tap("lalt", "f12")
    t.get("xram:$B400", 1).get("song_length").tap("lctrl", "z").get("song_length").tap("lctrl", "z").get("xram:$B400", 1)
    out = t.tap("lctrl", "y").tap("lctrl", "y").get("xram:$B400", 1).get("song_length").run().split()
    assert out == ["01", "05", "03", "00", "01", "05"], out


def undo_deep(t):
    """More than the log holds: the newest steps are whole"""
    s = Song()
    for r in range(32):
        for ch in range(9):
            s.put(r, ch, C4)
    t.song(s).tap("space").tap("lctrl", "a").tap("lctrl", "a")
    states = [(C4, LEAD)]
    for i in range(6):          # Six steps of 288 cells, by turns a note and an instrument
        t.tap(*(["lshift", "f4"] if i % 2 else ["equal"]), then=40)
        note, inst = states[-1]
        states.append((note, inst + 1) if i % 2 else (note + 1, inst))
    t.get("xram:0", 1440)
    for _ in range(5):
        t.tap("lctrl", "z", then=40).get("xram:0", 1440)
    out = t.run()
    got = [{v[:2] for v in cells(out, i).values()} for i in range(6)]
    assert got == [{states[i]} for i in (6, 5, 4, 3, 3, 3)], got


def block(t):
    """Copying a block, pasting it twice, mixing it in, and cutting"""
    t.song(scale()).tap("space")
    select(t, 1, 1).tap("lctrl", "c").tap("0x29")
    for k in ["down"] * 7 + ["right"] * 4:
        t.tap(k)
    t.tap("lctrl", "v").tap("lctrl", "v").get("xram:0", 1440)
    t.tap("lctrl", "z").get("xram:0", 1440).tap("lctrl", "z").get("xram:0", 1440)
    out = t.run()
    both, first, none = (cells(out, i) for i in range(3))
    src = cells(scale().cells[:1440].hex(" ").upper())
    copy = lambda row: {(row + r, 5 + c): src[r, c] for r in range(2) for c in range(2)}
    assert both == {**src, **copy(8), **copy(10)} and first == {**src, **copy(8)} and none == src, both


def block_mix(t):
    """Ctrl+Shift+V fills only what's empty; Ctrl+X takes away; the edge cuts it off"""
    s = scale().put(8, 8, C4 + 30)
    t.song(s).tap("space")
    select(t, 1, 1).tap("lctrl", "x").get("xram:0", 1440)
    for k in ["down"] * 7 + ["right"] * 7:
        t.tap(k)
    out = t.tap("lctrl", "lshift", "v").get("xram:0", 1440).get("cur_row").get("cur_channel").run()
    cut, mixed = cells(out), cells(out, 1)
    src = cells(s.cells[:1440].hex(" ").upper())
    assert cut == {k: v for k, v in src.items() if k[0] > 1 or k[1] > 1}, cut
    assert mixed == {**cut, (8, 8): src[8, 8], (9, 8): src[1, 0]}, (mixed, out[-12:])


def block_nudge(t):
    """A selection is transposed as one step, and empty cells stay so"""
    t.song(scale()).tap("space")
    select(t, 5, 1).tap("equal").tap("equal").get("xram:0", 1440)
    out = t.tap("lctrl", "z").get("xram:0", 1440).run()
    src = cells(scale().cells[:1440].hex(" ").upper())
    assert cells(out) == {k: (v[0] + 2 * (k[1] < 2), *v[1:]) for k, v in src.items()}, cells(out)
    assert cells(out, 1) == src


def edits_on_time(t):
    """Changing, pasting and undoing a whole pattern while the music plays another"""
    s = Song(150, [0, 1])
    for p in range(3):
        for r in range(32):
            for ch in range(9):
                s.put(r, ch, C4 + ch, pat=p)
    t.song(s).tap("space").tap("f6").play(True)("run 4", "release enter").tap("f10").tap("f10").tap("lctrl", "a").tap("lctrl", "a").tap("lctrl", "c")
    t.s += ["wait seq+%d 2 300" % SEQ_ROW]
    keys = ["equal", "minus", "lctrl z", "lctrl y", "lctrl a", "lctrl v", "lctrl lshift i", "lctrl lshift d"]
    for i in range(300):
        if i % 12 == 0: t(*(f"press {k}" for k in keys[i // 12 % 8].split()))
        if i % 12 == 6: t(*(f"release {k}" for k in keys[i // 12 % 8].split()))
        t.watch(1)
    got = hits(t.frames())[1:]
    on_time([g - got[0] for g in got], range(0, 600, 6), 46)


def undo_take(t):
    """What's erased by recording over it comes back, a pass at a time"""
    s = Song(240)
    for r in range(32):
        s.put(r, 0, C4)
    t.song(s).tap("space").tap("lctrl", "r").play()("run 40", "release enter", "run 4").tap("enter").get("xram:0", 1440)
    out = t.tap("lctrl", "z").get("xram:0", 1440).run()
    assert 0 < len(cells(out)) < 30 and len(cells(out, 1)) == 32, (len(cells(out)), len(cells(out, 1)))


def export_keeps(t):
    """Exporting with Record on and Overwrite set erases nothing"""
    t.song(scale()).tap("space").tap("lctrl", "r").tap("lctrl", "e", then=300)
    assert len(cells(t.get("xram:0", 1440).run())) == 12


def files(t):
    """The list has folders, then songs, by name; it can be typed at, and goes into folders and back"""
    for name in ("zeta.rpt", "ALPHA.RPT", "Mid.RPT", "NOTES.TXT", ".HID.RPT"):
        (t.dir / name).write_bytes(Song(100).bytes())
    (t.dir / "SONGS").mkdir(exist_ok=True)
    (t.dir / "SONGS" / "INNER.RPT").write_bytes(Song(200).bytes())
    t.song(Song()).tap("lctrl", "o", then=20).get("files_count").get("files_at").shot("list")
    t.tap("z").get("files_at").tap("home").tap("s").tap("enter", then=20).get("files_count").shot("folder")
    t.tap("enter", then=40).get(f"seq+{SEQ_BPM}").get("active_filename", 9)
    out = t.shot("loaded").run().split()
    # "..", SONGS, ALPHA, Mid, TEST, zeta
    assert out[:3] == ["06", "04", "05"] and out[3] == "02" and out[4] == "C8", out
    assert bytes.fromhex("".join(out[5:])) == b"INNER.RPT", out


def files_escape(t):
    """Esc goes back to the folder it was in, so that a save goes there"""
    (t.dir / "SONGS").mkdir(exist_ok=True)
    t.song(Song()).tap("lctrl", "o", then=20).tap("s").tap("enter", then=20).tap("0x29", then=20)
    t.tap("lctrl", "s", then=10).tap("backspace").tap("backspace").tap("backspace").tap("backspace").tap("2").tap("enter", then=60).run()
    assert (t.dir / "TEST2").exists() and not list((t.dir / "SONGS").iterdir()), list(t.dir.iterdir())


def files_on_time(t):
    """The music plays on while a folder is read and gone through"""
    for i in range(120):
        (t.dir / f"S{i * 37 % 120:03}.RPT").write_bytes(b"")
    s = Song()
    for r in range(32):
        for ch in range(9):
            s.put(r, ch, C4 + ch)
    t.song(s).play()("wait seq+%d 2 300" % SEQ_ROW, "release enter")
    for i in range(240):
        if i == 10: t("press lctrl", "press o")
        if i == 14: t("release o", "release lctrl")
        if i > 60 and i % 6 == 0: t("press pagedown" if i % 12 else "release pagedown")
        t.watch(1)
    got = hits(t.frames())[1:]
    on_time([g - got[0] for g in got], range(0, 600, 6), 36)


ASKS = 2        # DIALOG_UNSAVED, in src/song.h


def unsaved(t):
    """It asks when there's something to lose, and only then"""
    t.song(Song())
    def asks(key="o"):
        t.tap("lctrl", key, then=20).get("is_dialog_active").get("dialog").tap("0x29")
    asks()                                              # 0: as it was loaded
    t.tap("space").tap("x")
    asks()                                              # 1: a note
    asks("q")                                           # 2
    t.tap("lctrl", "z")
    asks()                                              # 3: undone
    t.tap("lctrl", "y").tap("lctrl", "s").tap("enter", then=60)
    asks()                                              # 4: saved
    t.tap("lctrl", "z")
    asks()                                              # 5: not as in the file
    t.tap("lctrl", "y")
    asks()                                              # 6: it is again
    t.tap("lctrl", "z").tap("c")                        # Another note, as far along as the saved one
    asks()                                              # 7
    t.tap("lctrl", "s").tap("enter", then=60).tap("f7")
    asks()                                              # 8: the BPM
    out = t.tap("lctrl", "s").tap("enter", then=60).tap("lctrl", "o", then=20).get("dialog").run().split()
    got = [int(b) == ASKS for b in out[1:18:2]] + [int(out[18]) == ASKS]
    assert got == [False, True, True, False, False, True, False, True, True, False] and set(out[0:18:2]) == {"01"}, out


def unsaved_same_step(t):
    """A held key's step doesn't go on past a save"""
    t.song(Song().put(0, note=C4)).tap("space").tap("equal").tap("lctrl", "s").tap("enter", then=60).tap("equal")
    out = t.tap("lctrl", "o", then=20).get("dialog").tap("0x29").tap("lctrl", "z").get("xram:0").run().split()
    assert out == ["02", "3D"], out


def unsaved_save(t):
    """S saves, and then goes on to the list, or quits"""
    t.song(Song()).tap("space").tap("x").tap("lctrl", "o", then=20).shot("asks").tap("s").tap("enter", then=80)
    out = t.get("is_dialog_active").get("dialog").tap("0x29").tap("c").tap("lctrl", "q", then=20).tap("s").tap("enter", then=120).run().split()
    data = (t.dir / "TEST.RPT").read_bytes()[10 + 2816:]
    assert out == ["01", "01"] and data[0] == 62 and data[45] == 64, (out, data[0], data[45])


def unsaved_discard(t):
    """D goes on without saving; Esc in the save dialog goes nowhere"""
    before = Song().bytes()
    t.song(Song()).tap("space").tap("x").tap("lctrl", "q", then=20).tap("s").tap("0x29", then=10).get("is_dialog_active")
    t.tap("lctrl", "s").tap("0x29").get("is_dialog_active").tap("lctrl", "o", then=20).tap("d", then=20).get("dialog").get("files_typed")
    out = t.tap("enter", then=60).get("xram:0").run().split()
    assert out == ["00", "00", "01", "00", "00"] and (t.dir / "TEST.RPT").read_bytes() == before, out


def save_cut_off(t):
    """Whenever the power goes, a whole song is there: the old one or the new"""
    old = Song().put(5, note=C4).bytes()
    seen = set()
    for wait in range(24):
        u = Tracker(t.dir, str(wait))
        u.song(old)("run 200", "press space", "run 20", "release space", "run 20", "press x", "run 20", "release x", "run 20")
        u("press lctrl", "run 20", "press s", "run 20", "release s lctrl", "run 60", "press enter", f"run {wait}")
        u.args = ["--phi2", "1000", *u.args]        # Slower, for more frames to a save
        u.run()
        left = {f.name: f.read_bytes() for f in u.dir.iterdir() if f.name in ("TEST.RPT", "TEST.$$$")}
        song = left.get("TEST.RPT", left.get("TEST.$$$"))
        assert song and len(song) == len(old), (wait, {k: len(v) for k, v in left.items()})
        seen.add((len(left.get("TEST.$$$", b"")), song == old))
    assert any(0 < n < len(old) for n, _ in seen) and (0, False) in seen, f"it was never cut off in the middle: {seen}"


def save_fails(t):
    """The old song stays, and the change still counts as unsaved"""
    old = Song().put(5, note=C4).bytes()
    (t.dir / "TEST.$$$").mkdir(exist_ok=True)       # So it can't be made
    out = t.song(old).tap("space").tap("x").tap("lctrl", "s", then=10).tap("enter", then=60).tap("lctrl", "o", then=20).get("dialog").run().split()
    assert out == ["02"] and (t.dir / "TEST.RPT").read_bytes() == old, out


PATCH = "01 4B F1 50 00 01 00 D2 76 00 06".split()     # What Song gives every instrument


def changed(line):
    """An instrument that was dumped: only the bytes that aren't as they were"""
    return {i: b for i, (a, b) in enumerate(zip(PATCH, line.split())) if a != b}


def patch_edit(t):
    """Every kind of setting, each going back by itself"""
    t.song(Song()).tap("tab")
    t.tap("equal").get("user_bank", 11)                             # 0: attack is at its end
    t.tap("minus").tap("right").tap("equal").get("user_bank", 11)   # 1: attack less, decay more, in the same byte
    t.tap("lctrl", "z").get("user_bank", 11)                        # 2
    t.tap("lctrl", "z").get("user_bank", 11)                        # 3
    t.tap("down").tap("down").tap("equal").tap("down").tap("equal").get("user_bank", 11)     # 4: wave, key level
    t.tap("left").tap("lshift", "equal").get("user_bank", 11)       # 5: four louder
    t.tap("right").tap("right").tap("equal").tap("down").tap("equal").get("user_bank", 11)   # 6: the carrier has no level; tremolo
    t.tap("down").tap("down").tap("equal").tap("right").tap("equal").get("user_bank", 11)    # 7: feedback, additive
    out = [changed(l) for l in t.run().splitlines()]
    five = {4: "01", 1: "47"}
    assert out[:4] == [{}, {2: "E2"}, {2: "E1"}, {}], out
    # The key level's bits are the other way about: 1.5 dB is 2. It was 1, 3 dB, and is now 6
    assert out[4] == {4: "01", 1: "CB"} and out[5] == {4: "01", 1: "C7"}, out
    assert out[6] == {**out[5], 5: "81"} and out[7] == {**out[6], 10: "09"}, out


def patch_live(t):
    """What's held changes as it sounds, also by undoing; and only the channels with that instrument"""
    s = Song().put(0, 1, note=C4)
    t.song(s).tap("tab")("press z", "run 6").watch(1).tap("minus").watch(1)
    for k in ["right"] * 3 + ["down"] * 3:
        t.tap(k)
    f = t.tap("equal").watch(1)("release z", "run 4").tap("lctrl", "z").tap("lctrl", "z").watch(1).frames()
    assert [x.regs[0x60] for x in f] == [0xF1, 0xE1, 0xE1, 0xF1], [hex(x.regs[0x60]) for x in f]
    assert [x.regs[0x43] for x in f] == [0, 0, 0x80, 0], [hex(x.regs[0x43]) for x in f]


def patch_copy(t):
    """To another instrument; and back to the bank's; and nothing is recorded meanwhile"""
    t.song(Song()).tap("space").tap("tab").tap("minus").tap("z").tap("lctrl", "c").tap("f4").tap("lctrl", "v").get("user_bank+11", 11)
    t.tap("delete").get("user_bank+11", 11).get("gm_bank+11", 11).tap("lctrl", "z").get("user_bank+11", 11).get("xram:0", 5)
    out = t.tap("0x29").tap("x").get("xram:0", 5).run().splitlines()
    assert changed(out[0]) == {2: "E1"} and out[1] == out[2] != out[0] == out[3] and out[4].split()[0] == "00" and out[5].split()[0] == "3E", out


def patch_saved(t):
    """An instrument counts as a change, and is in the file"""
    t.song(Song()).tap("tab").tap("minus").tap("lctrl", "o", then=20).get("dialog").tap("s").tap("enter", then=80)
    assert t.run().split()[0] == "02" and (t.dir / "TEST.RPT").read_bytes()[12] == 0xE1


def typing(t):
    """Four digits and on to the next row; what's there can be changed by the digit; no notes, even with Record on"""
    t.song(Song().put(1, note=C4, effect=0x1111)).tap("space").tap("0x31")
    for k in "a207" "f":
        t.tap(k)
    t.tap("right").tap("3").get("xram:0", 1440).get("cur_row").tap("lctrl", "z").get("xram:0", 1440)
    out = t.tap("lctrl", "z").tap("0x31").tap("z").get("xram:0", 1440).run()
    lines = out.splitlines()
    one = cells(out)
    assert one == {(0, 0): (0, 0, 0, 0xA207), (1, 0): (C4, LEAD, 63, 0xF131)}, one
    at = next(i for i, l in enumerate(lines) if len(l.split()) == 1)
    rest = "\n".join(lines[at + 1:])
    assert lines[at] == "01" and cells(rest) == {**one, (1, 0): (C4, LEAD, 63, 0x1111)}, (lines[at], cells(rest))
    assert cells(rest, 1)[1, 0][3] == 0x1111 and cells(rest, 1)[0, 0][3] == 0 and cells(rest, 1)[0, 0][0], cells(rest, 1)


def typing_playing(t):
    """The cursor stays put while the song plays"""
    s = Song()
    for r in range(32):
        s.put(r, 0, C4)
    t.song(s).play()("run 30", "release enter").tap("0x31").get("cur_row").tap("1", then=20).tap("2", then=20).tap("3", then=20).get("cur_row")
    out = t.tap("4").get("cur_row").tap("0x31", then=30).get("cur_row").run().split()
    assert out[0] == out[1] and int(out[2], 16) == int(out[0], 16) + 1 and out[3] != out[2], out


def rows(t):
    """Rows go in and come out, of a channel, all of them, or what's selected"""
    s = scale().put(31, 0, C4 + 40)
    t.song(s).tap("space").tap("down").tap("lctrl", "i").get("xram:0", 1440).tap("lctrl", "z").get("xram:0", 1440)
    t.tap("lctrl", "lshift", "d", then=30).get("xram:0", 1440).tap("lctrl", "z", then=30)
    select(t, 0, 1).tap("insert", then=30).get("xram:0", 1440)
    out = t.run()
    src = cells(s.cells[:1440].hex(" ").upper())
    move = lambda chans, by, at: {(r + by if c in chans and r >= at else r, c): v for (r, c), v in src.items()
                                  if not (c in chans and (r + by > 31 or by < 0 and r == at + by + 1))}
    assert cells(out) == move([0], 1, 1) and cells(out, 1) == src, cells(out)
    want = {(r - 1 if r > 1 else r, c): v for (r, c), v in src.items() if r != 1}
    assert cells(out, 2) == want, cells(out, 2)
    assert cells(out, 3) == move([0, 1], 1, 1), cells(out, 3)


def memory(t):
    """There's a KB for the stack, and it never comes near using it up"""
    t.song((ROOT / "music/DEMO.RPT").read_bytes())
    t.args = ["--memfill", "85", *t.args]
    t.tap("space").tap("lctrl", "a").tap("lctrl", "c").tap("lctrl", "v", then=30).tap("lctrl", "z", then=30).tap("lctrl", "o", then=30).tap("d", then=30).tap("0x29")
    t.play(True)("run 300").tap("tab").tap("equal").tap("lctrl", "e", then=300)
    out = t("dump __heap_start ($FF00-address(__heap_start))").run()
    free = bytes.fromhex("".join(l for l in out.splitlines() if re.fullmatch(r"([0-9A-F]{2} ?)+", l.strip())))
    gap = max(len(m) for m in re.findall(b"U+", free))
    assert len(free) >= 1024 and gap >= 768, (len(free), gap)


def files_many(t):
    """More than there's room for"""
    for i in range(200):
        (t.dir / f"S{i:03}.RPT").write_bytes(b"")
    out = t.song(Song()).tap("lctrl", "o", then=60).get("files_count").tap("end").get("files_at").shot("many").tap("0x29").tap("enter").run().split()
    assert out == ["A0", "9F"], out


TESTS = {f"clock_{b}": clock(b) for b in (60, 97, 150, 173, 240)}
TESTS |= {f"arp_{b}": arp(b) for b in (110, 150, 240)}
TESTS |= {f"echo_{b}": echo(b) for b in (125, 150)}
TESTS |= {f"vibrato_{n}": vibrato(i) for i, n in enumerate(("sine", "triangle", "square"))}
TESTS |= {f.__name__: f for f in (busy, strum, cut, cut_arp, echo_again, retrigger, portamento, slide, slide_tempo, vibrato_off, tremolo, fine,
                                  generator, stop, layers, save_load, not_a_song, export, vgm, keyboard, transpose, follow, undo, undo_noop,
                                  undo_order, undo_deep, undo_take, block, block_mix, block_nudge, edits_on_time, export_keeps, files, files_escape, files_on_time, unsaved, unsaved_same_step, unsaved_save, unsaved_discard, save_cut_off, save_fails, memory, patch_edit, patch_live,
                                  patch_copy, patch_saved, typing, typing_playing, rows,
                                  files_many)}
TESTS |= {"demo": demo("DEMO", 12, [2, 3, 2, 5, 4, 5, 6, 7, 6, 7, 8, 9]), "chopper": demo("CHOPPER", 8, list(range(8)))}


def main():
    p = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    p.add_argument("names", nargs="*")
    p.add_argument("--out")
    p.add_argument("--list", action="store_true")
    a = p.parse_args()
    if a.list:
        print(*TESTS, sep="\n")
        return 0
    names = [n for n in TESTS if not a.names or any(n == x or n.startswith(x + "_") for x in a.names)]
    if not names:
        p.error("no such test")
    start, bad = time.time(), 0
    with tempfile.TemporaryDirectory() as tmp, ThreadPoolExecutor(6) as pool:
        out = Path(a.out or tmp).resolve()

        def one(name):
            try:
                TESTS[name](Tracker(out, name))
            except Exception as e:  # noqa: BLE001
                return f"{type(e).__name__}: {str(e)[:600]}"

        for name, error in zip(names, pool.map(one, names)):
            bad += error is not None
            print(f"{'FAIL' if error else 'ok  '} {name}" + (f"\n     {error}" if error else ""), flush=True)
    print(f"{len(names) - bad} of {len(names)} passed in {time.time() - start:.0f} s")
    return bad > 0


if __name__ == "__main__":
    sys.exit(main())
