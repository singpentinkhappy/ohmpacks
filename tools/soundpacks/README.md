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
| `casa/` | Javanese gamelan of Casa da Musica (single notes) | Artistic License 2.0 | Wikimedia Commons |

`sf2.py` is a small SoundFont 2 reader (sample data, zones, loops, root keys).

The builder prints each pack's size. The bundled set is kept around 25 MB so the
installers stay small; bigger packs belong in the downloader only (left out of
`sounds/` in the repository and served from a release instead).
