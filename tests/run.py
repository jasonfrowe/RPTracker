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
    assert len(off) <= 8 and all(i in rows and reg == 0xA0 for i, reg in off), off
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


TESTS = {f"clock_{b}": clock(b) for b in (60, 97, 150, 173, 240)}
TESTS |= {f"arp_{b}": arp(b) for b in (110, 150, 240)}
TESTS |= {f"echo_{b}": echo(b) for b in (125, 150)}
TESTS |= {f"vibrato_{n}": vibrato(i) for i, n in enumerate(("sine", "triangle", "square"))}
TESTS |= {f.__name__: f for f in (busy, strum, cut, cut_arp, echo_again, retrigger, portamento, slide, slide_tempo, vibrato_off, tremolo, fine,
                                  generator, stop, layers, save_load, not_a_song, export, vgm, keyboard, transpose, follow)}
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
