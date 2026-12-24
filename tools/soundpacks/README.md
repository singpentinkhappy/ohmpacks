# Sound pack builder

Builds `sounds/` (see `docs/sound-packs.md`) from free sample libraries.

```
pip install numpy soundfile zstandard   # plus ffmpeg with libvorbis on PATH
python3 tools/soundpacks/build_packs.py --src <sources> --out sounds [--only keys drums ...]
```

`<sources>` holds the downloaded libraries:

| Folder | What | License | Where |
|---|---|---|---|
| `salamander-piano/` | Salamander Grand Piano V3 (48 kHz 24-bit WAV) | CC-BY 3.0, Alexander Holm | archive.org `SalamanderGrandPianoV3` |
| `salamander-drums/OH/` | Salamander Drumkit, overhead mics | CC-BY-SA 3.0, Alexander Holm | archive.org `SalamanderDrumkit` |
| `vsco/ms1`, `vsco/ms2` | VSCO 2 Community Edition and VCSL samples | CC0 | npm `@minicut/music-samples-1`, `-2` |
| `tonejs/<name>/` | nbrosowsky tonejs-instruments | CC-BY 3.0, Nicholaus Brosowsky | npm `tonejs-instrument-<name>-mp3` |
| `freepats/freepats-general-midi.sf2` | FreePats General MIDI (only its CC0 presets are used) | CC0 | freepats.zenvoid.org |
| `ir/` | Guitar cabinet impulse responses | CC-BY 3.0, David Fau Casquel | freesound / IR collection |
| `casa/` | Javanese gamelan of Casa da Musica (single notes, files named `<Group>_<code>.wav`, e.g. `Saron_SBPL1.wav`) | Artistic License 2.0 | GitHub `Digitopia/CDM-GAMELAN-SAMPLE-LIBRARY` |
| `gh/aliexpress-erhu` | Erhu | CC0 | GitHub `sfzinstruments/aliexpress-erhu` |
| `gh/XSXB-Band-Samples` | Guzheng (only `guzheng.sfz` is used) | CC0 | GitHub `sparklecatta-lang/XSXB-Band-Samples` |
| `gh/SP-Kora`, `gh/SP-Bamboo-Flute`, `gh/SimonePiervergili-Ukulele`, `gh/SimonePiervergili-HohnerSilverstar` | Kora, bamboo flute (bansuri), ukulele, harmonica | CC0 | GitHub `NeoSoundFonts/...` |
| `gh/jlearman.SteelDrum` | Steel drum | Unlicense | GitHub `sfzinstruments/jlearman.SteelDrum` |
| `gh/ganjo` | Banjo | CC0 | GitHub `sfzinstruments/ganjo` |
| `gh/Daegeum-Sanjo-Sampler` | Daegeum | MIT | GitHub `jonijonii/Daegeum-Sanjo-Sampler` |
| `gh/fp-world-percussion`, `gh/fp-hang-D-minor` | Darbuka strokes, handpan (hang in D minor) | CC0 | FreePats, GitHub `freepats/world-percussion`, `freepats/hang-D-minor` |
| `freesound/<id>.ogg` | Qanun, sitar, oud, ney, gayageum, baglama, angklung, talempong, glass harp, singing bowl, tabla, darbuka, rebana (pack `world-more`); suling, koto, shakuhachi, rindik, water drops, wind, whisper, stones, plates, bamboo (pack `world-extra`) | CC0, CC-BY 3.0/4.0 (per sound) | Freesound: `python3 tools/soundpacks/fetch_freesound.py --src <sources>` downloads the sounds listed in `freesound.json` |
| `commons/<file>.wav` | Kacapi indung and kacapi rincik in four tunings (pack `world-commons`) | CC-BY-SA 4.0, Salomo Christian Hutajulu (ISBI Bandung) | Wikimedia Commons, Category:Sounds of kacapi: the files listed in `commons.json` |

`freesound.json` says which sounds each instrument of the `world-more` and `world-extra` packs
(its `pack` field, `world-more` when missing) uses: whole
files (single notes, drum strokes) or notes cut out of longer performances (a start, a
length and the measured pitch; chosen by pitch tracking as the steadiest note per semitone).
Found sounds are not tuned: their roots are set by hand (`exact`), and `normalize_each` makes
every take of an instrument as loud as the others because they come from different recordings.

`commons.json` lists the Wikimedia Commons files and the notes cut from them, in the same
zone format as `freesound.json`. The kacapi recordings pluck the strings one after another, so
each note is cut from its onset to the next one; the top of the kacapi range comes from the rincik.

`sfz.py` reads SFZ maps (regions, inherited opcodes, `#include`). Roots come from the
maps and are fine-tuned to the measured pitch (within 80 cents); the gamelan is tuned by
measurement because its tuning is not 12-TET. Full license texts the libraries ask to
ship are copied to `sounds/licenses/`, and `sounds/CREDITS.md` is written by the builder.

`sf2.py` is a small SoundFont 2 reader (sample data, zones, loops, root keys).

The builder prints each pack's size. The bundled set is kept around 25 MB so the
installers stay small; bigger packs belong in the downloader only (left out of
`sounds/` in the repository and served from a release instead).
