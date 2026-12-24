#!/usr/bin/env python3
"""Builds the OHMPACKS sound packs (sounds/<pack>/pack.json + Ogg Vorbis samples)
from openly licensed sample libraries.

Every source is free to redistribute, also commercially (CC0, CC-BY, CC-BY-SA,
Artistic 2.0). See sounds/CREDITS.md for who made what. Get the sources first
(see SOURCES below and tools/soundpacks/README.md), then:

    python3 tools/soundpacks/build_packs.py --src ~/sample-sources --out sounds

What it does to every sample: mono, trims silence before the attack, cuts the
tail where it has died away (or loops sustained notes with a baked-in crossfade
so they can be held), fades the end, keeps the instrument's relative levels
(velocity layers stay louder or softer than each other) and encodes Ogg Vorbis.
Pitches are read from the file names and checked against the detected pitch;
the gamelan samples are tuned by measurement because their tuning is not 12-TET.
"""

import argparse
import glob
import json
import math
import os
import re
import shutil
import subprocess
import sys
import tempfile

import numpy as np
import soundfile as sf

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
from sf2 import SoundFont
from sfz import read_sfz  # noqa: E402

NOTE = {"C": 0, "D": 2, "E": 4, "F": 5, "G": 7, "A": 9, "B": 11}

LICENSES = {
    "salamander-piano": ("CC-BY 3.0", "Salamander Grand Piano V3 by Alexander Holm",
                         "https://archive.org/details/SalamanderGrandPianoV3"),
    "salamander-drums": ("CC-BY-SA 3.0", "Salamander Drumkit by Alexander Holm",
                         "https://archive.org/details/SalamanderDrumkit"),
    "vsco": ("CC0", "VSCO 2 Community Edition by Versilian Studios (Sam Gossner)", "https://github.com/sgossner/VSCO-2-CE"),
    "vcsl": ("CC0", "Versilian Community Sample Library by Versilian Studios", "https://github.com/sgossner/VCSL"),
    "freepats": ("CC0", "FreePats project (freepats.zenvoid.org), CC0 instruments only", "https://freepats.zenvoid.org/"),
    "tonejs": ("CC-BY 3.0", "tonejs-instruments samples by Nicholaus Brosowsky", "https://github.com/nbrosowsky/tonejs-instruments"),
    "casa": ("Artistic License 2.0", "Javanese gamelan of Casa da Musica (Porto), sample library by Digitopia",
             "https://github.com/Digitopia/CDM-GAMELAN-SAMPLE-LIBRARY"),
    "erhu": ("CC0", "Aliexpress Erhu samples (sfzinstruments)", "https://github.com/sfzinstruments/aliexpress-erhu"),
    "guzheng": ("CC0", "Guzheng samples by Pufermufin (Freesound), mapped by XSXB-Band-Samples",
                "https://github.com/sparklecatta-lang/XSXB-Band-Samples"),
    "sp-kora": ("CC0", "Kora samples by Simone Piervergili", "https://github.com/NeoSoundFonts/SP-Kora"),
    "sp-flute": ("CC0", "Bamboo flute samples by Simone Piervergili", "https://github.com/NeoSoundFonts/SP-Bamboo-Flute"),
    "sp-ukulele": ("CC0", "Ukulele samples by Simone Piervergili", "https://github.com/NeoSoundFonts/SimonePiervergili-Ukulele"),
    "sp-harmonica": ("CC0", "Harmonica samples by Simone Piervergili",
                     "https://github.com/NeoSoundFonts/SimonePiervergili-HohnerSilverstar"),
    "jsteel": ("Unlicense", "jSteelDrum by Jeff Learman", "https://github.com/sfzinstruments/jlearman.SteelDrum"),
    "ganjo": ("CC0", "Ganjo (guitar banjo) samples (sfzinstruments)", "https://github.com/sfzinstruments/ganjo"),
    "daegeum": ("MIT", "Daegeum Sanjo Sampler by jonijonii", "https://github.com/jonijonii/Daegeum-Sanjo-Sampler"),
    "fp-hang": ("CC0", "Hang in D minor by the FreePats project", "https://freepats.zenvoid.org/ChromaticPercussion/hang.html"),
    "fau-ir": ("CC-BY 3.0", "Guitar cabinet impulse responses by David Fau Casquel (Bestplugins)",
               "https://archive.org/details/ImpulseResponses"),
}


def note_to_midi(name):
    """'A#1', 'Cs3', 'F#3', 'Eb2' -> MIDI (C4 = 60)."""
    m = re.fullmatch(r"([A-Ga-g])([#sb]?)(-?\d)", name)
    if not m:
        raise ValueError(name)
    n = NOTE[m.group(1).upper()] + {"#": 1, "s": 1, "b": -1, "": 0}[m.group(2)]
    return (int(m.group(3)) + 1) * 12 + n


def load(path):
    try:
        x, sr = sf.read(path, dtype="float32", always_2d=True)
    except Exception:  # anything libsndfile cannot read goes through ffmpeg
        with tempfile.TemporaryDirectory() as tmp:
            out = os.path.join(tmp, "x.wav")
            subprocess.run(["ffmpeg", "-loglevel", "error", "-y", "-i", path, out], check=True)
            x, sr = sf.read(out, dtype="float32", always_2d=True)
    return x.mean(axis=1), sr


# ---- pitch ------------------------------------------------------------------
def spectral_f0(x, sr, fmin=60.0, fmax=3000.0):
    """Fundamental of a struck metal bar or kettle: the lowest strong spectral peak."""
    on = int(np.argmax(np.abs(x) > 0.1 * np.max(np.abs(x))))
    seg = x[on + int(0.05 * sr): on + int(0.05 * sr) + int(1.5 * sr)]
    if len(seg) < 4096:
        seg = x[on:on + 8192]
    n = 1 << int(math.ceil(math.log2(max(len(seg), 1 << 15))))
    spec = np.abs(np.fft.rfft(seg * np.hanning(len(seg)), n))
    freqs = np.fft.rfftfreq(n, 1 / sr)
    band = (freqs >= fmin) & (freqs <= fmax)
    s, f = spec[band], freqs[band]
    peak = s.max()
    # local maxima above 25 % of the strongest
    idx = [i for i in range(1, len(s) - 1) if s[i] > s[i - 1] and s[i] >= s[i + 1] and s[i] > 0.25 * peak]
    i = idx[0] if idx else int(np.argmax(s))
    # parabolic interpolation on the log magnitude
    a, b, c = np.log(s[i - 1] + 1e-12), np.log(s[i] + 1e-12), np.log(s[i + 1] + 1e-12)
    shift = 0.5 * (a - c) / (a - 2 * b + c) if (a - 2 * b + c) != 0 else 0
    return float(f[i] + shift * (f[1] - f[0]))


def fine_root(x, sr, root, max_cents=80):
    """The root moved to the measured pitch when the recording is a little out of tune
    (within max_cents); bigger differences are other partials and are ignored."""
    f = 440.0 * 2 ** ((root - 69) / 12)
    on = int(np.argmax(np.abs(x) > 0.1 * (np.max(np.abs(x)) + 1e-12)))
    seg = x[on + int(0.05 * sr): on + int(0.8 * sr)]
    if len(seg) < int(0.2 * sr):
        return root
    n = 1 << 17
    spec = np.log(np.abs(np.fft.rfft(seg * np.hanning(len(seg)), n)) + 1e-9)
    res = sr / n
    best = None
    for c in np.exp(np.linspace(np.log(f / 1.1), np.log(f * 1.1), 400)):
        ks = [k for k in range(1, 7) if k * c < sr / 2 - 100]
        sc = sum(spec[int(k * c / res)] for k in ks) / len(ks)
        if best is None or sc > best[0]:
            best = (sc, c)
    cents = 1200 * np.log2(best[1] / f)
    return root + cents / 100 if abs(cents) <= max_cents else root


def hz_to_midi(hz):
    return 69 + 12 * math.log2(hz / 440.0)


def checked_root(named_midi, x, sr, label, offset=0):
    """The named note, moved an octave when the recording clearly sounds in another
    one (libraries differ on which octave C4 is). Looks at the spectrum: a note's
    fundamental, or at least its harmonics, line up with the named pitch class."""
    on = int(np.argmax(np.abs(x) > 0.1 * (np.max(np.abs(x)) + 1e-12)))
    seg = x[on + int(0.1 * sr): on + int(1.1 * sr)]
    if len(seg) < int(0.25 * sr):
        return float(named_midi)
    n = 1 << 16
    spec = np.abs(np.fft.rfft(seg * np.hanning(len(seg)), n))
    res = sr / n

    def level(hz):
        if hz < 20 or hz > sr / 2 - 100:
            return 0.0
        i = int(hz / res)
        w = max(2, int(hz * 0.03 / res))
        return float(spec[max(0, i - w): i + w + 1].max())

    peak = spec[int(20 / res):].max() + 1e-12
    f = 440.0 * 2 ** ((named_midi - 69) / 12)
    octs = 0
    if level(f) < 0.02 * peak and level(2 * f) > 0.1 * peak:
        octs = 1      # nothing at the named pitch: it sounds an octave up
    elif level(f / 2) > 0.3 * peak and level(1.5 * f) > 0.05 * peak:
        octs = -1     # a strong sub-octave with its odd harmonic: an octave down
    # Only a warning: weak fundamentals of low notes fool this test, and every library
    # here names its octaves consistently, so the library's offset decides.
    if octs * 12 != offset:
        print(f"    check {label}: named {named_midi}{offset:+d}, spectrum suggests {named_midi + 12 * octs}")
    return float(named_midi + offset)


# ---- shaping ----------------------------------------------------------------
def trim_start(x, thresh_db=-50):
    peak = np.max(np.abs(x)) + 1e-12
    on = np.argmax(np.abs(x) > peak * 10 ** (thresh_db / 20))
    return x[max(0, on - 32):]


def tail_end(x, sr, floor_db=-60, max_s=8.0):
    """Index where the note has died away to floor_db below its peak (RMS, 20 ms)."""
    win = int(0.02 * sr)
    peak = np.max(np.abs(x)) + 1e-12
    n = len(x) // win
    if n == 0:
        return len(x)
    rms = np.sqrt(np.mean(x[: n * win].reshape(n, win) ** 2, axis=1))
    above = np.where(rms > peak * 10 ** (floor_db / 20))[0]
    end = (above[-1] + 1) * win if len(above) else len(x)
    return min(end, len(x), int(max_s * sr))


def fade_out(x, sr, ms=60):
    n = min(len(x), int(ms * 0.001 * sr))
    if n > 1:
        x = x.copy()
        x[-n:] *= np.cos(np.linspace(0, np.pi / 2, n)) ** 2
    return x


def make_loop(x, sr, start_s, end_s, xfade_s=0.25):
    """Bakes a crossfade so playing [loopStart, loopEnd) over and over is seamless.
    Returns (samples cut at loopEnd, loopStart, loopEnd)."""
    end_s = min(end_s, len(x) / sr - 0.05)
    start_s = min(start_s, end_s * 0.5)
    ls, le = int(start_s * sr), int(end_s * sr)
    # move the end to where the waveform best matches the loop start (one period search)
    ref = x[ls:ls + 2048]
    best, best_e = le, None
    for cand in range(le - 2000, le):
        seg = x[cand:cand + 2048]
        if len(seg) < 2048:
            continue
        e = np.sum((seg - ref) ** 2)
        if best_e is None or e < best_e:
            best, best_e = cand, e
    le = best
    xf = min(int(xfade_s * sr), ls, le - ls - 1)
    y = x[:le].copy()
    if xf > 16:
        t = np.linspace(0, 1, xf)
        gin, gout = np.sin(t * np.pi / 2), np.cos(t * np.pi / 2)
        y[le - xf:le] = x[le - xf:le] * gout + x[ls - xf:ls] * gin
    return y, ls, le


# ---- pack writer ------------------------------------------------------------
class Pack:
    def __init__(self, out, pid, name, quality):
        self.dir = os.path.join(out, pid)
        if os.path.isdir(self.dir):
            shutil.rmtree(self.dir)
        os.makedirs(self.dir)
        self.manifest = {"format": 1, "id": pid, "name": name, "version": 1, "instruments": [], "impulses": []}
        self.quality = quality
        self.pending = []  # (instrument dict, [(zone dict, audio, sr)])

    def instrument(self, iid, source, **fields):
        lic, credit, url = source if isinstance(source, tuple) else LICENSES[source]
        inst = {"id": iid, "license": lic, "credit": credit, "source": url, "zones": []}
        inst.update(fields)
        self.pending.append((inst, []))
        return inst

    def zone(self, x, sr, root=60.0, lo=0, hi=127, lo_vel=1, hi_vel=127, row=-1, loop=None, gain=1.0):
        self.pending[-1][1].append(({"root": round(root, 3), "lo": lo, "hi": hi, "loVel": lo_vel, "hiVel": hi_vel,
                                     "row": row, "gain": gain, "loop": loop}, x, sr))

    def impulse(self, iid, name, x, sr, source):
        lic, credit, url = LICENSES[source]
        fname = f"ir-{iid}.ogg"
        self._encode(x / (np.max(np.abs(x)) + 1e-12) * 0.9, sr, os.path.join(self.dir, fname), q=7)
        self.manifest["impulses"].append({"id": iid, "name": name, "file": fname, "license": lic, "credit": credit, "source": url})

    def _encode(self, x, sr, path, q=None):
        with tempfile.TemporaryDirectory() as tmp:
            wav = os.path.join(tmp, "x.wav")
            sf.write(wav, x.astype(np.float32), sr, subtype="FLOAT")
            subprocess.run(["ffmpeg", "-loglevel", "error", "-y", "-i", wav, "-c:a", "libvorbis",
                            "-q:a", str(q if q is not None else self.quality), path], check=True)

    def finish(self):
        for inst, zones in self.pending:
            if not zones:
                continue
            peak = max(np.max(np.abs(x)) for _, x, _ in zones) + 1e-12
            norm = 0.89 / peak  # the loudest sample of the instrument at -1 dBFS, others relative to it
            for k, (z, x, sr) in enumerate(zones):
                fname = f"{inst['id']}-{k:03d}.ogg"
                self._encode(x * norm, sr, os.path.join(self.dir, fname))
                zz = {"file": fname, "root": z["root"], "lo": z["lo"], "hi": z["hi"], "loVel": z["loVel"], "hiVel": z["hiVel"]}
                if z["row"] >= 0:
                    zz["row"] = z["row"]
                if z["gain"] != 1.0:
                    zz["gain"] = round(z["gain"], 3)
                if z["loop"]:
                    zz["loopStart"], zz["loopEnd"] = int(z["loop"][0]), int(z["loop"][1])
                inst["zones"].append(zz)
            self.manifest["instruments"].append(inst)
        with open(os.path.join(self.dir, "pack.json"), "w") as f:
            json.dump(self.manifest, f, indent=1)
        size = sum(os.path.getsize(p) for p in glob.glob(os.path.join(self.dir, "*")))
        print(f"  pack {self.manifest['id']}: {len(self.manifest['instruments'])} instruments, "
              f"{len(self.manifest['impulses'])} IRs, {size / 1e6:.1f} MB")


def shaped(x, sr, max_s, floor_db=-60):
    x = trim_start(x)
    x = x[:tail_end(x, sr, floor_db, max_s)]
    return fade_out(x, sr)


def looped(x, sr, keep_s=4.0, loop_from=1.2, xfade=0.3):
    """A sustained note cut to keep_s seconds with a loop over its steady part."""
    x = trim_start(x)
    y, ls, le = make_loop(x, sr, loop_from, keep_s, xfade)
    return y, (ls, le)


def vel_ranges(n):
    """n velocity layers over 1..127, soft to loud."""
    edges = [1] + [int(round(1 + 126 * (k / n) ** 0.8)) for k in range(1, n)] + [128]
    return [(edges[k], edges[k + 1] - 1) for k in range(n)]


# ---- the packs ----------------------------------------------------------------
def build_keys(src, out, q):
    p = Pack(out, "keys", "Keys", q)
    # Grand Piano: Salamander, every minor third, 4 of its 16 velocity layers.
    sal = os.path.join(src, "salamander-piano", "SalamanderGrandPianoV3_OggVorbis", "ogg")
    p.instrument("piano", "salamander-piano", release=0.45, velTrack=0.35)
    layers = [4, 8, 12, 16]
    for name in ["A0", "C1", "D#1", "F#1", "A1", "C2", "D#2", "F#2", "A2", "C3", "D#3", "F#3", "A3", "C4", "D#4", "F#4",
                 "A4", "C5", "D#5", "F#5", "A5", "C6", "D#6", "F#6", "A6", "C7", "D#7", "F#7", "A7", "C8"]:
        midi = note_to_midi(name)
        max_s = 7.0 if midi < 48 else 5.5 if midi < 72 else 3.5
        for (lo, hi), v in zip(vel_ranges(len(layers)), layers):
            x, sr = load(os.path.join(sal, f"{name}v{v}.ogg"))
            p.zone(shaped(x, sr, max_s), sr, root=midi, lo_vel=lo, hi_vel=hi)
    # Upright Piano: VSCO 2 CE (one dynamic, every major third, files numbered).
    files = sorted(glob.glob(os.path.join(src, "vsco", "**", "Upright Piano", "Player_dyn2_rr1_*.wav"), recursive=True),
                   key=lambda f: int(re.search(r"_(\d+)\.wav$", f).group(1)))
    if files:
        p.instrument("upright-piano", "vsco", release=0.4, velTrack=0.6)
        for f in files:
            x, sr = load(f)
            # file k sounds MIDI 21 + 2k (A0 upwards in major thirds; checked by measuring)
            k = int(re.search(r"_(\d+)\.wav$", f).group(1))
            p.zone(shaped(x, sr, 5.0), sr, root=21 + 2 * k)
    # Harmonium (India): tonejs, looped.
    tone_dir(p, src, "harmonium", "harmonium", sustain=True, release=0.2)
    p.finish()


def tone_dir(p, src, folder, iid, sustain=False, release=0.3, max_s=5.0, vel_track=0.7, **fields):
    files = glob.glob(os.path.join(src, "tonejs", folder, "package", "*.mp3"))
    if not files:
        print(f"  (no tonejs {folder})")
        return
    p.instrument(iid, "tonejs", release=release, velTrack=vel_track, **fields)
    for f in sorted(files):
        name = os.path.basename(f)[:-4]
        if not re.fullmatch(r"[A-G]s?\d", name):
            continue  # alternate takes ("F2 v2")
        x, sr = load(f)
        root = checked_root(note_to_midi(name), x, sr, f"{iid} {name}")
        if sustain:
            y, loop = looped(x, sr, keep_s=min(3.5, len(x) / sr - 0.2), loop_from=1.0, xfade=0.25)
            p.zone(y, sr, root=root, loop=loop)
        else:
            p.zone(shaped(x, sr, max_s), sr, root=root)


def vsco_sus(p, files, iid, pattern, keep_s=4.0, release=0.35, vel_track=0.5, max_rr=1, **fields):
    """VSCO sustained notes: <...>_<note>_v<k>[_...].wav, looped."""
    groups = {}
    for f in files:
        m = re.search(pattern, os.path.basename(f))
        if not m:
            continue
        groups.setdefault((m.group("note"), int(m.group("v"))), []).append(f)
    if not groups:
        print(f"  (no files for {iid})")
        return
    levels = sorted({v for _, v in groups})
    ranges = dict(zip(levels, vel_ranges(len(levels))))
    p.instrument(iid, "vsco", release=release, velTrack=vel_track, **fields)
    roots = {}
    for (note, v), fs in sorted(groups.items()):
        for f in sorted(fs)[:max_rr]:
            x, sr = load(f)
            if note not in roots:
                roots[note] = checked_root(note_to_midi(note), x, sr, f"{iid} {note}", offset=12)  # VSCO: C3 = middle C
            # notes that only exist in some layers still answer every velocity of their layer
            lo, hi = ranges[v]
            y, loop = looped(x, sr, keep_s=min(keep_s, len(x) / sr - 0.3), loop_from=1.2)
            p.zone(y, sr, root=roots[note], lo_vel=lo, hi_vel=hi, loop=loop)


def build_orchestra(src, out, q, sfont):
    p = Pack(out, "orchestra", "Orchestra", q)
    vsco = os.path.join(src, "vsco")
    allwav = glob.glob(os.path.join(vsco, "**", "*.wav"), recursive=True)
    sec = [f for f in allwav if "Violin Section" in f or ("Cello Section" in f and "/susvib/" in f)]
    # String Section: cellos below C3 (MIDI 48... VSCO names checked by pitch), violins above.
    vsco_sus(p, [f for f in sec if "Violin Section" in f], "strings", r"_(?P<note>[A-G]#?\d)_v(?P<v>\d)", keep_s=4.5,
             release=0.5, vel_track=0.4)
    cello_inst = len(p.pending)
    vsco_sus(p, [f for f in sec if "Cello Section" in f], "cello-section", r"_(?P<note>[A-G]#?\d)_v(?P<v>\d)",
             keep_s=4.5, release=0.5, vel_track=0.4)
    # merge cello zones below the violins' lowest root into the String Section
    if len(p.pending) > cello_inst:
        strings, czones = p.pending[0], p.pending[cello_inst][1]
        vmin = min(z["root"] for z, _, _ in strings[1])
        strings[1].extend((z, x, sr) for z, x, sr in czones if z["root"] < vmin)
    spic = [f for f in allwav if "Cello Section" in f and "/spic/" in f]
    groups = {}
    for f in spic:
        m = re.search(r"_(?P<note>[A-G]#?\d)_v(?P<v>\d)_RR(?P<rr>\d)", os.path.basename(f))
        if m:
            groups.setdefault(int(m.group("v")), []).append((m.group("note"), f))
    if groups:
        p.instrument("staccato-strings", "vsco", release=0.15, velTrack=0.5)
        ranges = dict(zip(sorted(groups), vel_ranges(len(groups))))
        roots = {}
        for v, items in sorted(groups.items()):
            for note, f in sorted(items):
                x, sr = load(f)
                if note not in roots:
                    roots[note] = checked_root(note_to_midi(note), x, sr, f"spic {note}", offset=12)
                lo, hi = ranges[v]
                p.zone(shaped(x, sr, 1.5), sr, root=roots[note], lo_vel=lo, hi_vel=hi)
    brass = {"french-horn": "F Horn", "trombone": "Tenor Trombone", "tuba": "Tuba"}
    for iid, folder in brass.items():
        vsco_sus(p, [f for f in allwav if f"/{folder}/" in f], iid, r"_sus_(?P<note>[A-G]#?\d)_v(?P<v>\d)", keep_s=4.0,
                 release=0.3, vel_track=0.4)
    for folder, iid in [("violin", "violin"), ("cello", "cello"), ("contrabass", "contrabass")]:
        tone_dir(p, src, folder, iid, sustain=True, release=0.35)
    tone_dir(p, src, "trumpet", "trumpet", sustain=True, release=0.25)
    tone_dir(p, src, "flute", "flute", sustain=True, release=0.25)
    # FreePats CC0 recordings (from its General MIDI SoundFont)
    if sfont:
        for prog, iid, sus, rel in [(66, "tenor-sax", True, 0.25), (71, "clarinet", True, 0.25), (74, "recorder", True, 0.2),
                                    (46, "harp", False, 0.6), (47, "timpani", False, 1.2)]:
            sf2_instrument(p, sfont, prog, iid, release=rel)
    p.finish()


def sf2_instrument(p, sfont, prog, iid, release=0.3, keep_s=6.0, rows=None, **fields):
    zones = sfont.preset_zones(0, prog)
    if not zones:
        print(f"  (no preset {prog})")
        return
    p.instrument(iid, "freepats", release=release, velTrack=0.6, **fields)
    seen = set()
    for z in zones:
        key = (z["sample"], z["loVel"], z["hiVel"])
        if key in seen or z["stype"] == 4:  # skip duplicates and the left half of stereo pairs
            continue
        seen.add(key)
        x, sr = z["data"], z["rate"]
        gain = 10 ** (-z["atten"] / 20)
        if z["loop"]:
            ls, le = z["loop"]
            ls, le = max(0, ls), min(len(x), le)
            # keep up to the loop end; the loop the instrument maker set is used as is
            x = x[:le]
            p.zone(x * gain, sr, root=z["root"], lo=z["lo"], hi=z["hi"], lo_vel=z["loVel"], hi_vel=z["hiVel"], loop=(ls, le))
        else:
            p.zone(shaped(x, sr, keep_s) * gain, sr, root=z["root"], lo=z["lo"], hi=z["hi"], lo_vel=z["loVel"],
                   hi_vel=z["hiVel"])


def build_guitars(src, out, q, sfont):
    p = Pack(out, "guitars", "Guitars and Bass", q)
    tone_dir(p, src, "guitar-acoustic", "aguitar", release=0.35, max_s=5.0)
    if sfont:
        sf2_instrument(p, sfont, 27, "eguitar", release=0.25)
        sf2_instrument(p, sfont, 24, "nylon-guitar", release=0.35)
    tone_dir(p, src, "bass-electric", "electric-bass", release=0.15, max_s=4.0)
    p.finish()


def sfz_instrument(p, path, iid, source, base_dir=None, keep=None, mode="pluck", max_s=5.0, release=0.3,
                   vel_track=0.7, max_rr=2, check=True, key_offset=0, **fields):
    """An instrument from an SFZ map. mode: "pluck" (cut at the tail), "loop" (the
    map's loop points) or "sustain" (a loop made here). keep: filter on regions."""
    if not os.path.exists(path):
        print(f"  (no {path})")
        return
    regions = [r for r in read_sfz(path, base_dir) if os.path.exists(r["path"]) and r.get("trigger", "attack") == "attack"]
    if keep:
        regions = [r for r in regions if keep(r)]
    if not regions:
        print(f"  (no regions in {path})")
        return
    p.instrument(iid, source, release=release, velTrack=vel_track, **fields)
    count = {}
    checked = {}
    for r in regions:
        lo_vel = int(r.get("xfin_lovel", r["lovel"])) if "xfin_lovel" in r else r["lovel"]
        hi_vel = int(r["xfout_lovel"]) - 1 if "xfout_lovel" in r else r["hivel"]
        k = (r["lokey"], r["hikey"], lo_vel, hi_vel)
        count[k] = count.get(k, 0) + 1
        if count[k] > max_rr:
            continue
        x, sr = load(r["path"])
        named = r["pitch_keycenter"]
        if check and named not in checked:
            checked[named] = checked_root(named, x, sr, f"{iid} {os.path.basename(r['path'])}", offset=key_offset)
        # key_offset: the map is written an octave off (its player transposes)
        root = fine_root(x, sr, named + key_offset - r["tune"] / 100.0)
        r = dict(r, lokey=r["lokey"] + key_offset, hikey=r["hikey"] + key_offset)
        gain = 10 ** (r["volume"] / 20)
        if mode == "loop" and "loop_start" in r and "loop_end" in r:
            ls, le = int(r["loop_start"]), int(r["loop_end"])
            p.zone(x[:le] * gain, sr, root=root, lo=r["lokey"], hi=r["hikey"], lo_vel=lo_vel, hi_vel=hi_vel, loop=(ls, le))
        elif mode == "sustain":
            y, loop = looped(x, sr, keep_s=min(4.0, len(x) / sr - 0.3), loop_from=min(1.0, len(x) / sr / 3))
            p.zone(y * gain, sr, root=root, lo=r["lokey"], hi=r["hikey"], lo_vel=lo_vel, hi_vel=hi_vel, loop=loop)
        else:
            p.zone(shaped(x, sr, max_s) * gain, sr, root=root, lo=r["lokey"], hi=r["hikey"], lo_vel=lo_vel, hi_vel=hi_vel)


def build_world(src, out, q, sfont):
    p = Pack(out, "world", "World and Mallets", q)
    p.manifest["version"] = 2
    if sfont:
        for prog, iid, rel in [(108, "kalimba", 0.5), (79, "ocarina", 0.2), (109, "bagpipe", 0.2), (13, "xylophone", 0.3),
                               (14, "tubular-bells", 2.0)]:
            sf2_instrument(p, sfont, prog, iid, release=rel)
    gh = os.path.join(src, "gh")
    erhu = os.path.join(gh, "aliexpress-erhu", "Programs")
    sfz_instrument(p, os.path.join(erhu, "modules", "maps", "erhu_sus_map.sfz"), "erhu", "erhu", base_dir=erhu,
                   mode="sustain", release=0.3, vel_track=0.5, max_rr=1, key_offset=12)
    sfz_instrument(p, os.path.join(gh, "XSXB-Band-Samples", "guzheng.sfz"), "guzheng", "guzheng", max_s=6.0, release=0.6,
                   max_rr=2)
    sfz_instrument(p, os.path.join(gh, "SP-Kora", "Kora.sfz"), "kora", "sp-kora", max_s=4.0, release=0.5)
    sfz_instrument(p, os.path.join(gh, "SP-Bamboo-Flute", "Bamboo Flute.sfz"), "bansuri", "sp-flute", mode="loop",
                   release=0.25, vel_track=0.5)
    sfz_instrument(p, os.path.join(gh, "jlearman.SteelDrum", "jSteelDrum.sfz"), "steel-drum", "jsteel", max_s=3.0,
                   release=0.4, vel_track=0.6, max_rr=1)
    sfz_instrument(p, os.path.join(gh, "ganjo", "ganjo.sfz"), "banjo", "ganjo", max_s=3.0, release=0.25, max_rr=1)
    sfz_instrument(p, os.path.join(gh, "SimonePiervergili-Ukulele", "Mahalo Hano Ukulele.sfz"), "ukulele", "sp-ukulele",
                   max_s=3.0, release=0.3)
    sfz_instrument(p, os.path.join(gh, "SimonePiervergili-HohnerSilverstar", "Hohner Silverstar.sfz"), "harmonica",
                   "sp-harmonica", mode="loop", release=0.15, vel_track=0.5)
    dg = os.path.join(gh, "Daegeum-Sanjo-Sampler")
    preset = os.path.join(dg, "Daegeum_Sanjo_Final.dspreset")
    if os.path.exists(preset):
        files = sorted(set(re.findall(r'path="([^"]+)" rootNote="(\d+)"', open(preset, encoding="utf-8").read())),
                       key=lambda t: int(t[1]))
        p.instrument("daegeum", "daegeum", release=0.3, velTrack=0.5)
        for fpath, root in files:
            x, sr = load(os.path.join(dg, fpath))
            root = fine_root(x, sr, checked_root(int(root), x, sr, f"daegeum {fpath}"))
            y, loop = looped(x, sr, keep_s=min(3.5, len(x) / sr - 0.3), loop_from=min(1.0, len(x) / sr / 3))
            p.zone(y, sr, root=root, loop=loop)
    p.finish()


# ---- more world instruments (Freesound and FreePats) -------------------------------
LICENSE_NAMES = {"publicdomain/zero/1.0": "CC0", "licenses/by/3.0": "CC-BY 3.0", "licenses/by/4.0": "CC-BY 4.0"}


def freesound_credit(sounds, ids):
    """(license, credit, source) of an instrument made from these Freesound sounds."""
    lics, users = [], []
    for i in ids:
        s = sounds[str(i)]
        name = next(v for k, v in LICENSE_NAMES.items() if k in s["license"])
        if name not in lics:
            lics.append(name)
        if s["user"] not in users:
            users.append(s["user"])
    return (" and ".join(sorted(lics)), "Freesound recordings by " + ", ".join(users) + " (every sound: licenses/freesound.md)",
            "https://freesound.org")


def write_freesound_list(out, sounds, used):
    lines = ["# Freesound recordings used in the sound packs", "",
             "Each sound below was downloaded from Freesound (preview quality), trimmed, cut into single notes",
             "where it is a performance, tuned, normalized and converted to mono Ogg Vorbis. CC-BY sounds are",
             "credited here as their licenses ask; CC0 sounds are listed too, as thanks.", ""]
    for iid in sorted(used):
        lines += [f"## {iid}", ""]
        for i in sorted(set(used[iid])):
            s = sounds[str(i)]
            name = next(v for k, v in LICENSE_NAMES.items() if k in s["license"])
            lines.append(f"- \"{s['title']}\" by {s['user']}, {name} ({s['license']}): {s['url']}")
        lines.append("")
    os.makedirs(os.path.join(out, "licenses"), exist_ok=True)
    with open(os.path.join(out, "licenses", "freesound.md"), "w") as f:
        f.write("\n".join(lines))


def cut_zones(p, d, zones, clip):
    """The zones of one instrument of freesound.json or commons.json: clip(z, each) gives a zone's audio."""
    for z in zones:
        x, sr = clip(z, d.get("normalize_each", False))
        if "row" in z:
            p.zone(shaped(x, sr, d["max_s"], -55), sr, row=z["row"])
            continue
        if "root" in z:
            root = z["root"] if z.get("exact") else fine_root(x, sr, z["root"], max_cents=60)
        else:
            lo, hi = d["measure"]
            root = hz_to_midi(spectral_f0(trim_start(x), sr, lo, hi))
        if d.get("mode") == "sustain":
            y, loop = looped(x, sr, keep_s=min(4.0, len(x) / sr - 0.1), loop_from=min(1.0, len(x) / sr / 3), xfade=0.2)
            p.zone(y, sr, root=root, loop=loop)
        else:
            p.zone(shaped(x, sr, d.get("max_s", 4.0)), sr, root=root)


FREESOUND_PACKS = {"world-more": "More World Instruments", "world-extra": "More Indonesian, Japanese and Found Sounds"}


def build_freesound_pack(src, out, q, pid):
    """A pack made from the Freesound sounds in freesound.json: the instruments whose "pack"
    is pid (world-more when not given)."""
    spec_path = os.path.join(os.path.dirname(os.path.abspath(__file__)), "freesound.json")
    fs_dir = os.path.join(src, "freesound")
    if not os.path.isdir(fs_dir):
        print("  (no freesound sources: run fetch_freesound.py)")
        return
    spec = json.load(open(spec_path))
    sounds = spec["sounds"]
    p = Pack(out, pid, FREESOUND_PACKS[pid], q)

    def clip(z, each=False):
        x, sr = load(os.path.join(fs_dir, f"{z['id']}.ogg"))
        if "start" in z:
            a = int(max(0.0, z["start"] - 0.01) * sr)
            x = x[a:a + int((z["dur"] + 0.01) * sr)]
            x = fade_out(x, sr, 40)
        if each:  # found sounds from different recordings: each one as loud as the others
            x = x / (np.max(np.abs(x)) + 1e-12)
        return x, sr

    for iid, d in spec["instruments"].items():
        if d.get("pack", "world-more") != pid:
            continue
        zones = d["zones"]
        ids = [z["id"] for z in zones]
        fields = {"velTrack": d.get("vel_track", 0.7)}
        if "rows" in d:
            fields.update(oneShot=True, rows=d["rows"])
        else:
            fields["release"] = d.get("release", 0.3)
        if d.get("tuned"):
            fields["tuned"] = True
        if iid == "darbuka":
            # rows 0-2 from FreePats World Percussion (CC0), loud and soft takes as layers
            dar = os.path.join(src, "gh", "fp-world-percussion", "samples", "Darbuka")
            if not os.path.isdir(dar):
                continue
            lic, credit, url = freesound_credit(sounds, ids)
            p.instrument(iid, (lic, "FreePats World Percussion (CC0) and " + credit[0].lower() + credit[1:], url), **fields)
            for row, stem in enumerate(["doom_01", "tak_02", "pa_03"]):
                takes = []
                for f in sorted(glob.glob(os.path.join(dar, stem + "_*.flac"))):
                    x, sr = load(f)
                    takes.append((np.max(np.abs(x)), shaped(x, sr, d["max_s"], -55), sr))
                takes.sort(key=lambda t: t[0])
                layers = vel_ranges(3)
                for k, (_, x, sr) in enumerate(takes):
                    lo, hi = layers[min(2, k * 3 // len(takes))]
                    p.zone(x, sr, lo_vel=lo, hi_vel=hi, row=row)
        else:
            p.instrument(iid, freesound_credit(sounds, ids), **fields)
        cut_zones(p, d, zones, clip)
    if pid == "world-more":
        # Handpan: FreePats Hang in D minor (CC0), five takes of each of its ten notes
        hang = os.path.join(src, "gh", "fp-hang-D-minor", "Hang-D-minor 20220330.sfz")
        sfz_instrument(p, hang, "handpan", "fp-hang", max_s=6.0, release=1.5, vel_track=0.6, max_rr=3, check=False)
    p.finish()
    # the list covers every instrument of freesound.json, so building one pack keeps the others' credits
    write_freesound_list(out, sounds, {iid: [z["id"] for z in d["zones"]] for iid, d in spec["instruments"].items()})


# ---- Wikimedia Commons recordings (commons.json) ---------------------------------
def build_commons_pack(src, out, q):
    """Kacapi from the ISBI Bandung recordings on Wikimedia Commons (CC-BY-SA 4.0): each
    recording plays the strings one by one, so single notes are cut out of it."""
    spec = json.load(open(os.path.join(os.path.dirname(os.path.abspath(__file__)), "commons.json")))
    cdir = os.path.join(src, "commons")
    if not os.path.isdir(cdir):
        print("  (no commons sources: download the files listed in commons.json)")
        return
    files = spec["files"]
    p = Pack(out, "world-commons", "Kacapi (Sundanese Zither)", q)

    def clip(z, each=False):
        x, sr = load(os.path.join(cdir, files[z["file"]]["file"]))
        a = int(max(0.0, z["start"] - 0.01) * sr)
        x = fade_out(x[a:a + int((z["dur"] + 0.01) * sr)], sr, 40)
        if each:  # strings plucked harder or softer than their neighbours: all as loud as each other
            x = x / (np.max(np.abs(x)) + 1e-12)
        return x, sr

    used = {}
    for iid, d in spec["instruments"].items():
        keys = []
        for z in d["zones"]:
            if z["file"] not in keys:
                keys.append(z["file"])
        used[iid] = keys
        authors = sorted({files[k]["author"] for k in keys})
        lics = sorted({files[k]["license"] for k in keys})
        p.instrument(iid, (" and ".join(lics), "Wikimedia Commons recordings by " + ", ".join(authors)
                           + " (every file: licenses/commons.md)", "https://commons.wikimedia.org/wiki/Category:Sounds_of_kacapi"),
                     velTrack=d.get("vel_track", 0.7), release=d.get("release", 0.3))
        cut_zones(p, d, d["zones"], clip)
    p.finish()
    lines = ["# Wikimedia Commons recordings used in the sound packs", "",
             "Each file below was downloaded from Wikimedia Commons, cut into single notes, tuned,",
             "normalized and converted to mono Ogg Vorbis. The notes made from them are modified versions",
             "of these recordings and are shared under the same license (CC-BY-SA 4.0,",
             "https://creativecommons.org/licenses/by-sa/4.0/).", ""]
    for iid in sorted(used):
        lines += [f"## {iid}", ""]
        for k in used[iid]:
            f = files[k]
            lines.append(f"- \"{f['title']}\" by {f['author']}, {f['license']}: {f['url']}")
        lines.append("")
    with open(os.path.join(out, "licenses", "commons.md"), "w") as f:
        f.write("\n".join(lines))


# ---- drums ----------------------------------------------------------------------
def build_drums(src, out, q, sfont):
    p = Pack(out, "drums", "Drums and Percussion", q)
    oh = os.path.join(src, "salamander-drums", "OH")
    # Rows of the Drum Kit: the first six are the built-in kit's (Clap stays synthesized),
    # then the extra rows the sampled kit adds.
    rows = [
        ("Kick", [("kick_OH_P", 4), ("kick_OH_F", 4), ("kick_OH_FF", 4)], 1.2),
        ("Snare", [("snare_OH_Ghost", 3), ("snare_OH_MP", 3), ("snare_OH_F", 3), ("snare_OH_FF", 3)], 1.2),
        ("Hat", [("hihatClosed_OH_P", 4), ("hihatClosed_OH_F", 4)], 0.8),
        ("Open Hat", [("hihatOpen_OH_P", 2), ("hihatOpen_OH_F", 2), ("hihatOpen_OH_FF", 2)], 2.5),
        ("Clap", [], 0),
        ("Tom", [("hiTom_OH_P", 2), ("hiTom_OH_F", 2), ("hiTom_OH_FF", 2)], 2.0),
        ("Low Tom", [("loTom_OH_PP", 2), ("loTom_OH_MP", 2), ("loTom_OH_FF", 2)], 2.5),
        ("Crash", [("crash1_OH_P", 2), ("crash1_OH_FF", 2)], 4.0),
        ("Ride", [("ride1_OH_MP", 3), ("ride1_OH_FF", 2)], 3.5),
        ("Ride Bell", [("ride1Bell_OH_F", 2)], 3.0),
        ("Rim Click", [("snareStick_OH_F", 3)], 0.8),
        ("Pedal Hat", [("hihatFoot_OH_MP", 2)], 0.8),
        ("Cowbell", [("cowbell_P", 2), ("cowbell_FF", 2)], 1.0),
        ("Splash", [("splash1_OH_P", 1), ("splash1_OH_F", 2)], 3.0),
    ]
    if os.path.isdir(oh):
        p.instrument("drums", "salamander-drums", oneShot=True, velTrack=0.4, rows=[r[0] for r in rows])
        for row, (name, layers, max_s) in enumerate(rows):
            for (lo, hi), (stem, rr) in zip(vel_ranges(len(layers)), layers):
                files = sorted(glob.glob(os.path.join(oh, f"{stem}_[0-9]*.wav")),
                               key=lambda f: int(re.search(r"_(\d+)\.wav$", f).group(1)))
                # spread the round robins over the takes
                pick = [files[int(k * len(files) / rr)] for k in range(min(rr, len(files)))]
                for f in pick:
                    x, sr = load(f)
                    p.zone(shaped(x, sr, max_s, -55), sr, lo_vel=lo, hi_vel=hi, row=row)
    # Percussion: FreePats CC0 hand percussion (GM drum keys) + VCSL wood block and claves.
    if sfont:
        perc = [("Tambourine", 54), ("Cowbell", 56), ("Vibraslap", 58), ("Bongo High", 60), ("Bongo Low", 61),
                ("Conga Mute", 62), ("Conga Open", 63), ("Conga Low", 64), ("Agogo High", 67), ("Agogo Low", 68),
                ("Cabasa", 69), ("Maracas", 70), ("Guiro Short", 73), ("Guiro Long", 74), ("Claves", 75),
                ("Wood Block High", 76), ("Wood Block Low", 77), ("Triangle Mute", 80), ("Triangle Open", 81)]
        zones = sfont.preset_zones(128, 0)
        p.instrument("percussion", "freepats", oneShot=True, velTrack=0.5, rows=[n for n, _ in perc])
        for row, (name, key) in enumerate(perc):
            seen = set()
            for z in zones:
                if not (z["lo"] <= key <= z["hi"]) or z["stype"] == 4:
                    continue
                k = (z["sample"], z["loVel"])
                if k in seen:
                    continue
                seen.add(k)
                # play the sample at the pitch the key would give it
                x, sr = z["data"], z["rate"]
                ratio = 2 ** ((key - z["root"]) / 12)
                if abs(ratio - 1) > 1e-3:
                    idx = np.arange(0, len(x) - 1, ratio)
                    x = np.interp(idx, np.arange(len(x)), x).astype(np.float32)
                p.zone(shaped(x, sr, 3.0) * 10 ** (-z["atten"] / 20), sr, lo_vel=z["loVel"], hi_vel=z["hiVel"], row=row)
    p.finish()


# ---- gamelan --------------------------------------------------------------------
GAMELAN = {
    # id: (file prefixes, fmin, fmax, keep seconds, release)
    "saron": (["Saron_SB"], 300, 1400, 4.0, 0.25),
    "demung": (["Saron_SD"], 150, 700, 5.0, 0.3),
    "peking": (["Saron_SP"], 600, 2800, 3.0, 0.2),
    "bonang": (["Bonang_BB", "Bonang_BP"], 150, 2000, 4.0, 0.3),
    "gender": (["Gender_GB", "Gender_GP"], 100, 2000, 7.0, 0.4),
    "slenthem": (["Gender_GS"], 60, 500, 8.0, 0.5),
    "gambang": (["Gambang_G"], 100, 3000, 2.0, 0.15),
    "kenong": (["Kenong_K"], 150, 800, 6.0, 0.6),
    "kempul": (["Gong_GK"], 50, 400, 8.0, 1.2),
}


def build_gamelan(src, out, q):
    casa = os.path.join(src, "casa")
    files = sorted(glob.glob(os.path.join(casa, "*.ogg")) + glob.glob(os.path.join(casa, "*.wav")))
    if not files:
        print("  (no gamelan sources)")
        return
    p = Pack(out, "gamelan", "Javanese Gamelan", q)
    for iid, (prefixes, fmin, fmax, keep, rel) in GAMELAN.items():
        fs = [f for f in files if any(os.path.basename(f).startswith(px) for px in prefixes)]
        if iid == "kenong":  # 's' = left ringing; the plain ones are damped
            fs = [f for f in fs if os.path.basename(f)[:-4].endswith("s")]
        if iid == "kempul":
            fs = [f for f in fs if os.path.basename(f)[:-4].endswith("f")]
        if not fs:
            continue
        p.instrument(iid, "casa", release=rel, velTrack=0.8, tuned=True)
        report = []
        loaded = []
        for f in fs:
            x, sr = load(f)
            hz = spectral_f0(trim_start(x), sr, fmin, fmax)
            loaded.append((os.path.basename(f)[:-4], x, sr, hz))
        # Octave marks in the names: "h"/"hh" one or two octaves up, "l"/"ll" down from
        # the plain key. Where the spectrum lands on another partial, trust the name.
        measured = {stem: hz for stem, _, _, hz in loaded}
        for stem, x, sr, hz in loaded:
            m = re.match(r"(.*?\d)([hl]*)([sf]?)$", stem)
            if m and m.group(2):
                base = m.group(1) + m.group(3)
                octs = m.group(2).count("h") - m.group(2).count("l")
                if base in measured:
                    expected = measured[base] * 2.0 ** octs
                    if abs(12 * np.log2(hz / expected)) > 1.5:
                        print(f"    {stem}: measured {hz:.1f} Hz, the name says {expected:.1f} Hz")
                        hz = expected
            report.append((stem, round(hz, 1)))
            p.zone(shaped(x, sr, keep, -55), sr, root=hz_to_midi(hz))
        print("   ", iid, sorted(report, key=lambda r: r[1]))
    # Gong Ageng: the great gong and the suwukan, loud and soft strokes
    fs = {os.path.basename(f)[:-4]: f for f in files if os.path.basename(f).startswith(("Gong_GA", "Gong_GS"))}
    if fs:
        p.instrument("gong", "casa", release=2.5, velTrack=0.5, tuned=True)
        for name, (lo, hi) in [("Gong_GAp", (1, 80)), ("Gong_GAf", (81, 127)), ("Gong_GSp", (1, 80)), ("Gong_GSf", (81, 127))]:
            if name in fs:
                x, sr = load(fs[name])
                hz = spectral_f0(trim_start(x), sr, 30, 200)
                print("    gong", name, round(hz, 1))
                p.zone(shaped(x, sr, 12.0, -55), sr, root=hz_to_midi(hz), lo_vel=lo, hi_vel=hi)
    # Kendang: rows of the built-in instrument (Dhah, Tak, Tung, Ket) + more strokes
    strokes = [("Dhah", "Drums_kendhang_ageng_dha"), ("Tak", "Drums_ciblon_medium_tak"), ("Tung", "Drums_ciblon_medium_thung"),
               ("Ket", "Drums_ketipung_small_tak"), ("Dlang", "Drums_ciblon_medium_dlang"), ("Lung", "Drums_ciblon_medium_lung"),
               ("Tong", "Drums_ciblon_medium_tong"), ("Dhung", "Drums_ketipung_small_dhung")]
    byname = {os.path.basename(f)[:-4]: f for f in files}
    if all(s in byname for _, s in strokes[:4]):
        p.instrument("kendang", "casa", oneShot=True, velTrack=0.7, rows=[n for n, _ in strokes])
        for row, (_, stem) in enumerate(strokes):
            if stem in byname:
                x, sr = load(byname[stem])
                p.zone(shaped(x, sr, 2.0, -55), sr, row=row)
    # Kethuk and kempyang as a two-row instrument (colotomic punctuation)
    kk = [("Kethuk", "Kethuk_KtSL2s"), ("Kempyang", "Kempyang_KpSL1s"), ("Kethuk Damped", "Kethuk_KtSL2"),
          ("Kempyang Damped", "Kempyang_KpSL1")]
    if all(s in byname for _, s in kk):
        p.instrument("kethuk", "casa", oneShot=True, velTrack=0.7, rows=[n for n, _ in kk])
        for row, (_, stem) in enumerate(kk):
            x, sr = load(byname[stem])
            p.zone(shaped(x, sr, 3.0, -55), sr, row=row)
    p.finish()


def build_cabinets(src, out):
    p = Pack(out, "cabinets", "Recorded Cabinets", 7)
    names = [("AmpMix", "cab-a", "Recorded Cab A"), ("AmpMix2", "cab-b", "Recorded Cab B"), ("Axhom", "cab-c", "Recorded Cab C"),
             ("Bestplugins", "cab-d", "Recorded Cab D"), ("Bestplugins2", "cab-e", "Recorded Cab E"), ("mixxx", "cab-f", "Recorded Cab F")]
    for stem, iid, name in names:
        f = os.path.join(src, "ir", stem + ".wav")
        if not os.path.exists(f):
            continue
        x, sr = load(f)
        x = trim_start(x, -40)
        x = fade_out(x[:int(0.2 * sr)], sr, 20)
        p.impulse(iid, name, x, sr, "fau-ir")
    p.finish()


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("--src", required=True, help="folder with the downloaded sources (see README)")
    ap.add_argument("--out", required=True, help="the repository's sounds/ folder")
    ap.add_argument("--quality", type=float, default=4, help="Ogg Vorbis quality (0..10)")
    ap.add_argument("--only", nargs="*", help="build only these packs")
    a = ap.parse_args()
    sf2_path = os.path.join(a.src, "freepats", "freepats-general-midi.sf2")
    sfont = SoundFont(sf2_path) if os.path.exists(sf2_path) else None
    jobs = {
        "keys": lambda: build_keys(a.src, a.out, a.quality),
        "drums": lambda: build_drums(a.src, a.out, a.quality, sfont),
        "guitars": lambda: build_guitars(a.src, a.out, a.quality, sfont),
        "orchestra": lambda: build_orchestra(a.src, a.out, a.quality, sfont),
        "world": lambda: build_world(a.src, a.out, a.quality, sfont),
        "gamelan": lambda: build_gamelan(a.src, a.out, a.quality),
        "world-more": lambda: build_freesound_pack(a.src, a.out, a.quality, "world-more"),
        "world-extra": lambda: build_freesound_pack(a.src, a.out, a.quality, "world-extra"),
        "world-commons": lambda: build_commons_pack(a.src, a.out, a.quality),
        "cabinets": lambda: build_cabinets(a.src, a.out),
    }
    for name, job in jobs.items():
        if a.only and name not in a.only:
            continue
        print("building", name)
        job()
    # index of every pack, for the in-app downloader
    index = []
    for pj in sorted(glob.glob(os.path.join(a.out, "*", "pack.json"))):
        m = json.load(open(pj))
        d = os.path.dirname(pj)
        files = sorted(os.listdir(d))
        index.append({"id": m["id"], "name": m["name"], "version": m["version"], "files": files,
                      "bytes": sum(os.path.getsize(os.path.join(d, f)) for f in files),
                      "instruments": [i["id"] for i in m["instruments"]]})
    with open(os.path.join(a.out, "index.json"), "w") as f:
        json.dump({"format": 1, "packs": index}, f, indent=1)
    write_credits(a.out)


def write_credits(out):
    lines = ["# Credits for the recorded instruments", "",
             "Every sample in `sounds/` comes from a library whose license allows sharing it,",
             "also in a commercial app. Thank you to the people who recorded them.", ""]
    by = {}
    for pj in sorted(glob.glob(os.path.join(out, "*", "pack.json"))):
        m = json.load(open(pj))
        for i in m["instruments"] + m["impulses"]:
            by.setdefault((i["credit"], i["license"], i["source"]), []).append(f"{i['id']} ({m['id']})")
    for (credit, lic, url), ids in by.items():
        lines += [f"## {credit}", "", f"- License: {lic}", f"- Source: {url}", f"- Used for: {', '.join(ids)}", ""]
    lines += ["Samples were trimmed, looped, tuned, normalized and converted to mono Ogg Vorbis by",
              "`tools/soundpacks/build_packs.py`. CC-BY-SA samples (the drum kit) stay under CC-BY-SA 3.0;",
              "the Artistic License 2.0 samples (the gamelan) are modified versions, named as such here.",
              "MIT-licensed samples (the daegeum): Copyright (c) 2026 jonijonii, under the MIT License.",
              "Freesound recordings: every sound, its author, license and link is listed in",
              "`sounds/licenses/freesound.md`; notes were cut out of longer recordings where needed.",
              "Wikimedia Commons recordings (the kacapi): every file is listed in `sounds/licenses/commons.md`;",
              "the notes cut from them stay under CC-BY-SA 4.0.",
              "The full license texts are in `sounds/licenses/`.", ""]
    with open(os.path.join(out, "CREDITS.md"), "w") as f:
        f.write("\n".join(lines))


if __name__ == "__main__":
    main()
