"""Minimal SFZ reader for the sound pack builder.

Reads <control>/<global>/<master>/<group>/<region> headers with inherited
opcodes, #include and default_path, and returns one dict per region with the
sample's full path and the opcodes the builder uses (keys, velocities, pitch,
tune, volume, loop). Conditions on CCs, triggers other than attack and
random/sequence positions are kept as plain opcodes for the caller to filter.
"""

import os
import re

NOTE = {"c": 0, "d": 2, "e": 4, "f": 5, "g": 7, "a": 9, "b": 11}


def key_value(v):
    """An SFZ key: a MIDI number or a note name (C4 = 60, sharps # and flats b)."""
    v = v.strip()
    if re.fullmatch(r"-?\d+", v):
        return int(v)
    m = re.fullmatch(r"([a-gA-G])([#b]?)(-?\d+)", v)
    if not m:
        raise ValueError(f"bad key {v!r}")
    n = NOTE[m.group(1).lower()] + {"#": 1, "b": -1, "": 0}[m.group(2)]
    return n + 12 * (int(m.group(3)) + 1)


def _tokens(path, base_dir, seen=None):
    seen = seen or set()
    if path in seen:
        return
    seen.add(path)
    text = open(path, encoding="utf-8", errors="replace").read()
    text = re.sub(r"/\*.*?\*/", " ", text, flags=re.S)
    for line in text.splitlines():
        line = line.split("//")[0].strip()
        if not line:
            continue
        m = re.match(r'#include\s+"(.+)"', line)
        if m:
            inc = os.path.join(base_dir, m.group(1).replace("\\", "/"))
            if os.path.exists(inc):
                yield from _tokens(inc, base_dir, seen)
            continue
        if line.startswith("#"):
            continue
        # headers and opcodes; values may contain spaces (sample paths), so split on
        # "<header>" and on " name=" boundaries
        for part in re.split(r"(<\w+>)", line):
            part = part.strip()
            if not part:
                continue
            if re.fullmatch(r"<\w+>", part):
                yield ("header", part[1:-1])
                continue
            for m in re.finditer(r"(\w+)=(.*?)(?=\s+\w+=|$)", part):
                yield ("op", m.group(1), m.group(2).strip())


def read_sfz(path, base_dir=None):
    """Regions of an SFZ file. base_dir: where #include and sample paths start (the
    file's folder by default)."""
    base_dir = base_dir or os.path.dirname(os.path.abspath(path))
    levels = {"control": {}, "global": {}, "master": {}, "group": {}}
    order = ["control", "global", "master", "group"]
    regions, current, last = [], None, "control"

    def close():
        if current is not None:
            regions.append(current)

    for tok in _tokens(os.path.abspath(path), base_dir):
        if tok[0] == "header":
            close()
            current = None
            h = tok[1]
            if h == "region":
                current = {}
                for lv in order:
                    current.update(levels[lv])
            elif h in levels:
                last = h
                levels[h] = {}
                for lv in order[order.index(h) + 1:]:
                    levels[lv] = {}
            continue
        _, k, v = tok
        if current is not None:
            current[k] = v
        else:
            levels[last][k] = v
    close()
    out = []
    for r in regions:
        if "sample" not in r:
            continue
        sample = (r.get("default_path", "") + r["sample"]).replace("\\", "/")
        r = dict(r)
        r["path"] = os.path.normpath(os.path.join(base_dir, sample))
        if "key" in r:
            k = key_value(r["key"])
            r.setdefault("lokey", str(k))
            r.setdefault("hikey", str(k))
            r.setdefault("pitch_keycenter", str(k))
        r["lokey"] = key_value(r.get("lokey", "0"))
        r["hikey"] = key_value(r.get("hikey", "127"))
        r["pitch_keycenter"] = key_value(r.get("pitch_keycenter", "60"))
        r["lovel"] = int(r.get("lovel", 1))
        r["hivel"] = int(r.get("hivel", 127))
        r["tune"] = float(r.get("tune", 0))
        r["volume"] = float(r.get("volume", 0))
        out.append(r)
    return out

