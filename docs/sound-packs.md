# Sound packs (recorded instruments)

OHMPACKS synthesizes every instrument, and sound packs replace them with real
recordings where a free library exists. A pack is a folder:

```
sounds/<pack-id>/pack.json
sounds/<pack-id>/<instrument>-000.ogg ...
```

`pack.json` (format 1):

```json
{"format": 1, "id": "keys", "name": "Keys", "version": 1,
 "instruments": [{"id": "piano", "license": "CC-BY 3.0", "credit": "...", "source": "https://...",
   "attack": 0.001, "release": 0.4, "velTrack": 0.7, "oneShot": false,
   "rows": [],
   "zones": [{"file": "piano-000.ogg", "root": 21.0, "lo": 0, "hi": 22, "loVel": 1, "hiVel": 40,
              "row": -1, "gain": 1.0, "loopStart": 1000, "loopEnd": 90000}]}],
 "impulses": [{"id": "cab-a", "name": "Recorded Cab A", "file": "ir-cab-a.ogg", "license": "...", "credit": "...", "source": "..."}]}
```

- `id` is a built-in instrument id. The recorded version replaces it, and the
  synthesized one stays as the fallback (when the pack is missing, or Sound
  Packs > "Use recorded instruments" is off). Songs do not change.
- `root` is the MIDI note of the sample (fractions for tunings that are not
  12-TET). Zones cover `lo..hi` keys and `loVel..hiVel` velocities; zones with
  the same range alternate (round robin).
- Drum instruments use `rows` (names of the kit's rows) and `row` on each zone.
  Rows the pack has no sample for keep the synthesized sound.
- `loopStart`/`loopEnd` (frames) loop a sustained note; the crossfade is baked
  into the file.
- Samples are mono Ogg Vorbis. File names must stay inside the pack folder.

## Where the app looks

1. `$OHM_SOUNDS` (for testing)
2. Next to the app: `Sounds/` beside the executable (Windows, Linux), inside the
   bundle (`OHMPACKS.app/Contents/Resources/Sounds`, iOS `OHMPACKS.app/Sounds`),
   `usr/share/ohmpacks/Sounds` in the AppImage.
3. The person's folder (downloads, wins over the bundled copy):
   `%APPDATA%\OHMPACKS\Sounds`, `~/Library/Application Support/OHMPACKS/Sounds`,
   `~/.config/OHMPACKS/Sounds`.

Only `pack.json` is read at start. An instrument's samples are decoded on a
background thread the first time a song uses it, and the song is rebuilt when
they are ready (export waits for them).

File > Sound Packs... lists `sounds/index.json` from this repository's `main`
branch, downloads or updates a pack into the person's folder, removes it again,
and shows the credits. Android has no bundled packs yet and downloads them there.

## Building the packs

`tools/soundpacks/build_packs.py` turns the source libraries into packs: picks
notes and velocity layers, checks the pitch, trims, loops, normalizes and
encodes. See `tools/soundpacks/README.md` for the sources and the command.
Licenses must allow redistribution in a commercial app (CC0, CC-BY, CC-BY-SA,
Artistic License 2.0); every instrument carries its license and credit, and
`sounds/CREDITS.md` lists them all.
