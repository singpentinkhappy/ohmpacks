#!/usr/bin/env python3
"""Writes core/src/NfkdTable.inc: Unicode NFKD decompositions (BMP, without the
Hangul syllables, which are decomposed by a formula). The natural voices only
know decomposed characters, so "é" has to reach them as "e" + U+0301.

    python3 tools/voices/make_nfkd_table.py
"""
import pathlib
import unicodedata

OUT = pathlib.Path(__file__).resolve().parents[2] / "core" / "src" / "NfkdTable.inc"


def rows(values, fmt, per_line):
    lines = []
    for i in range(0, len(values), per_line):
        lines.append("    " + ",".join(fmt(v) for v in values[i:i + per_line]) + ",")
    return "\n".join(lines)


def main():
    points, offsets, pool = [], [], []
    for cp in range(0x80, 0x10000):
        if 0xAC00 <= cp <= 0xD7A3 or 0xD800 <= cp <= 0xDFFF:
            continue
        d = unicodedata.normalize("NFKD", chr(cp))
        if d == chr(cp) or any(ord(c) > 0xFFFF for c in d):
            continue
        points.append(cp)
        offsets.append(len(pool))
        pool.extend(ord(c) for c in d)
    offsets.append(len(pool))
    OUT.write_text(
        f"// Written by tools/voices/make_nfkd_table.py from Unicode {unicodedata.unidata_version}. Do not edit.\n"
        f"constexpr uint16_t kNfkdPoints[] = {{\n{rows(points, hex, 20)}\n}};\n"
        f"constexpr uint16_t kNfkdOffsets[] = {{\n{rows(offsets, str, 24)}\n}};\n"
        f"constexpr uint16_t kNfkdPool[] = {{\n{rows(pool, hex, 20)}\n}};\n")
    print(f"{OUT}: {len(points)} characters")


if __name__ == "__main__":
    main()
