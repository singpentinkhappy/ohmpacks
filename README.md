# OHMPACKS

An AI-assisted music production app (DAW) that is as easy as GarageBand, with pro depth and the
world's richest set of Indonesian traditional and world instruments, tuned in their own systems
(Pelog, Slendro, Maqam, Raga and more).

This repository is the native app: C++20 + JUCE 8, for Windows, macOS, and later iPad, Android and iPhone.
The browser prototype (v0.2) that shows the full product idea lives in `prototype/ohmpacks.html`.

## Status: Phase 0 (foundations)

- `core/`: JUCE-free, real-time safe core
  - tuning engine: 11 built-in scales and tunings, Scala `.scl` import, scale-step to Hz and nearest MIDI note
  - DSP blocks: smoothed gain (no clicks), sine oscillator, peak meter
  - project model with `.ohm` JSON writer (same format as the prototype)
- `app/`: desktop app "hello audio": pick the audio device, play a tuned sine (try Pelog or Slendro)
  through a smoothed volume fader with a live level meter.
- `tests/`: core unit tests.
- `.github/workflows/build.yml`: builds Windows, macOS (universal) and Linux on every push and uploads the apps.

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
