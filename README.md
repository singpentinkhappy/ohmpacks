# OHMPACKS

An AI-assisted music production app (DAW) that is as easy as GarageBand, with pro depth and the
world's richest set of Indonesian traditional and world instruments, tuned in their own systems
(Pelog, Slendro, Maqam, Raga and more).

This repository is the native app: C++20 + JUCE 8, for Windows, macOS, and later iPad, Android and iPhone.
The browser prototype (v0.2) that shows the full product idea lives in `prototype/ohmpacks.html`.

## Status: Phase 1 (core DAW)

What the desktop app does now:

- **Arrange view**: instrument and audio tracks, track colours, rename/duplicate/delete, mute, solo,
  volume, live meters. Ruler: click to move the playhead, drag to set the loop.
- **Transport**: play/stop (Space), rewind (Enter), record, loop, metronome, tempo, song length,
  bar.beat display.
- **Key and scale for the whole song**: Major, Minor, Pelog, Slendro, Maqam Hijaz/Rast, Raga Bhairav,
  Hirajoshi and more. Notes are stored as scale steps, so changing the scale re-tunes everything.
- **Piano roll**: rows are the steps of the song's scale (Pelog shows gamelan numbers 1 to 7, drums show
  their sounds). Click to add, drag to move, drag the edge to resize, double-click to delete. Snap and
  quantize.
- **53 built-in instruments** with the same ids as the prototype: gamelan (Saron, Bonang, Gender,
  Kenong, Kempul, Gong Ageng), Kendang, Suling, Kacapi, Sasando, Sape', Angklung, Kolintang, Talempong,
  Jegog, Tifa, world instruments, found sounds, simple vocal voices, piano, synths and drums.
  Gamelan metal uses ombak beating. Pitch accuracy is tested to within 3 cents.
- **Musical typing**: the computer keyboard plays the selected instrument in the song's scale
  (A S D F G H J K L, octave Z/X, velocity C/V). Rec + Play records the notes into the track.
- **Audio recording**: Rec on an audio track records the microphone, lined up for device latency.
  Import WAV/AIFF/FLAC/OGG onto audio tracks.
- **Mixer**: channel strips with fader, pan, mute, solo and meters, plus master.
- **Undo/redo** for every edit (Ctrl/Cmd+Z, Ctrl/Cmd+Shift+Z).
- **Files**: save/open `.ohm` (zip with `project.json` and the recorded audio), open the web
  prototype's `*.ohm.json`, export the song as a 24-bit WAV.

Code layout:

- `core/`: JUCE-free, real-time safe core (tuning, JSON, project model, instruments, synth voices,
  playback engine with lock-free UI/audio hand-over, undo history). Tested by `tests/`.
- `app/`: the JUCE desktop app. `OHMPACKS --self-test` runs a headless save/open/export check (CI runs it).
- `.github/workflows/build.yml`: builds and tests Windows, macOS (universal) and Linux on every push.

## Build

```bash
cmake -S . -B build -DCMAKE_BUILD_TYPE=Release
cmake --build build --config Release
ctest --test-dir build -C Release
```

JUCE 8.0.4 is downloaded automatically. Core only (no JUCE): add `-DOHM_BUILD_APP=OFF`.

Linux needs: `libasound2-dev libfreetype-dev libx11-dev libxrandr-dev libxinerama-dev libxcursor-dev libxext-dev libfontconfig1-dev`.

## Roadmap

See `docs/roadmap.md` and the master prompt in `docs/master-prompt.md`.

## License note

JUCE 8 is dual-licensed (AGPLv3 or a commercial JUCE licence). A closed-source commercial
release of OHMPACKS needs a JUCE licence. Decide before the first public release.
