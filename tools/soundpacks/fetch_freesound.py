#!/usr/bin/env python3
"""Downloads the Freesound sounds listed in freesound.json into <sources>/freesound/<id>.ogg
(the high quality Ogg previews, no account needed), for build_packs.py.

    python3 tools/soundpacks/fetch_freesound.py --src <sources>

freesound.json holds, for each instrument, which sounds it uses and how: whole files
(single notes or drum strokes, with their measured pitch) or cuts out of longer
performances (start, length and the measured pitch of a clean note). The cuts were
chosen by pitch tracking: notes whose pitch holds steady, the clearest one per semitone.
Only CC0 and CC-BY sounds are listed; their authors are credited in sounds/licenses/freesound.md.
"""

import argparse
import json
import os
import re
import subprocess
import time

UA = "sample-pack-builder/0.1"


def fetch(url):
    return subprocess.run(["curl", "-sfL", "--retry", "3", "--max-time", "90", "-A", UA, url],
                          capture_output=True, check=True).stdout


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("--src", required=True)
    a = ap.parse_args()
    spec = json.load(open(os.path.join(os.path.dirname(os.path.abspath(__file__)), "freesound.json")))
    out = os.path.join(a.src, "freesound")
    os.makedirs(out, exist_ok=True)
    for sid, s in sorted(spec["sounds"].items(), key=lambda t: int(t[0])):
        path = os.path.join(out, sid + ".ogg")
        if os.path.exists(path):
            continue
        page = fetch(s["url"]).decode("utf-8", "replace")
        if s["license"].split("creativecommons.org/")[1] not in page:
            print(f"{sid}: the license on the page is not {s['license']} any more, skipped")
            continue
        m = re.search(r'data-ogg="([^"]+)-lq\.ogg"', page)
        if not m:
            print(f"{sid}: no preview found")
            continue
        with open(path, "wb") as f:
            f.write(fetch(m.group(1) + "-hq.ogg"))
        print(sid, s["title"])
        time.sleep(1)


if __name__ == "__main__":
    main()
