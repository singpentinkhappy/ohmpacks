# .ohm project format, version 1

A project is a zip container (`.ohm`) holding `project.json` plus audio, presets and samples.
The browser prototype saves the same JSON as `*.ohm.json`.

```json
{
  "format": "ohm",
  "version": 1,
  "title": "My song",
  "bpm": 76,
  "key": 2,
  "scale": "pelog",
  "bars": 8,
  "master": 0.8,
  "loop": { "on": true, "start": 0, "end": 16 },
  "rig": { "drive": {"on": true, "gain": 0.5}, "amp": {"gain": 0.45} },
  "tracks": [
    {
      "id": "t1", "name": "Saron", "inst": "saron",
      "vol": 0.8, "pan": 0, "rev": 0.2, "oct": 0,
      "mute": false, "solo": false, "lock": false, "amp": false, "color": "#4fa3ff",
      "notes": [ {"t": 0, "d": 0.9, "deg": 4, "v": 0.85, "ly": "rin"} ]
    },
    {
      "id": "t2", "name": "Vocal take", "kind": "audio", "inst": "audio", "arm": true,
      "vol": 0.8, "pan": 0, "notes": [],
      "clips": [ {"file": "audio/rec-1.wav", "t": 4, "len": 8, "off": 0.012, "gain": 1, "fin": 0.5, "fout": 1} ]
    }
  ]
}
```

| Field | Meaning |
|---|---|
| `key` | tonic, 0 = C … 11 = B |
| `scale` | tuning id: major, minor, harmonic, dorian, penta, pelog, slendro, hijaz, rast, bhairav, hirajoshi, or `scala` with an embedded table (v2) |
| `t`, `d` | start and length in beats (4/4) |
| `deg` | scale step (0 = tonic, N = octave up), or drum row for drum instruments |
| `v` | velocity 0..1 |
| `ly` | optional lyric syllable for vocal instruments |
| `lock` | AI Hybrid mode keeps this track unchanged |
| `amp` | track is routed through the Amp Rig |
| `fx` | insert effects in signal order: `[{"type": "amp", "on": true, "p": {"model": 4, "gain": 0.7}}]`. `type` is an effect id (`gate`, `compressor`, `eq`, `boost`, `overdrive`, `distortion`, `fuzz`, `wah`, `amp`, `cabinet`, `chorus`, `flanger`, `phaser`, `tremolo`, `autopan`, `delay`, `reverb`); `p` holds parameter values (a choice such as an amp model is its index); missing parameters use their defaults. At most 16 |
| `rev` | send to the shared hall reverb, 0..1 (post-fader) |

An effect slot may also have `"mods": [{"param": "rate", "src": "m1", "amt": 0.25}]`: modulators moving
its knobs, `amt` a fraction of the knob's range (-1..1), at most 4. New effect ids in Phase 4b:
`limiter`, `multiband`, `transient`, `deesser`, `tilteq`, `saturation`, `bitcrusher`, `ringmod`,
`width`, `utility`.

Phase 4c adds `ircab` (IR Cabinet) and `convreverb` (Convolution Reverb). Their slot may have
`"file": "ir/<name>.wav"`: the user's impulse response, stored in the .ohm zip under that path (next to
`audio/`), used when the `model` / `space` choice is its last entry, "User IR".

Song level (Phase 5a):

- `"sections": [{"name": "Chorus", "t": 32, "d": 32, "chords": [0, 4, 5, 3]}]`: the arrangement strip;
  `t` and `d` in beats, `chords` the chord root of each bar as a scale step (optional).
- `"ai"` (kept as an unknown key by older readers): the AI Compose request of the song (`prompt`,
  `genre`, `mood`, `bpm`, `key`, `scale`, `bars`, `energy`, `complexity`, `swing`, `lead`, `seed`, `var`).
  A track the composer wrote has `"ai": {"role": "bass", "var": 0}`.

Song level (Phase 6a):

- `"liveloops"` (kept as an unknown key by older readers): Live Loops scenes. `"off": {"2": ["t1"]}`
  lists, per scene (section index), the track ids switched off in it; `"scene"` is the last scene launched.

Song level (Phase 4b):

- `"masterFx": [...]`: the master bus chain, same form as a track's `fx`.
- `"mods": [{"id": "m1", "name": "LFO 1", "kind": "lfo", "shape": 0, "rate": 1.0, "sync": 5}, {"id": "m2",
  "name": "Follower 1", "kind": "follower", "src": "t2", "att": 10, "rel": 200, "floor": -48}]`. LFO shapes:
  Sine, Triangle, Square, Saw Up, Saw Down, Random, Smooth Random. `sync`: 0 free (`rate` in Hz), then
  4 bars, 2 bars, 1 bar, 1/2, 1/4, 1/8, 1/16, 1/4 dotted, 1/8 dotted, 1/4 triplet, 1/8 triplet. A follower
  reads the level of track `src`; `floor` (dB) reads as 0. At most 8.
- `"midi": [{"cc": 21, "ch": 0, "track": "master", "slot": 3, "param": "gain"}]`: controller mappings
  (`ch` 0 = any channel, `track` a track id or `master`, `slot` the index in that chain).
- `"captures": {"My Amp": {"type": "mlp28-16-8+fir256", "sr": 48000, ...}}`: amp captures by name (network
  weights, input and output scale, a 256-tap FIR and the training error). An `ampcapture` effect slot names its
  capture in `file`.
| `kind` | `inst` (default) or `audio` |
| `clips` | audio clips: `file` inside the container, `t` start beat, `len` length in beats, `off` seconds skipped at the start of the file (used for latency compensation), `gain` |
| `arm` | audio track is armed for recording |
| `loop` | loop region in beats |

Notes may also be written in the compact form `[t, d, deg, v]` (used by the AI composer).
Audio inside a `.ohm` container is stored as 24-bit WAV.

Rules: readers ignore unknown fields; writers keep them. A new major version comes with a migration
function `vN → vN+1`.

## Tuning and samplers (format version 1, added in Phase 2)

- `"scale": "custom"` with `"tuning": {"name", "cents": [0, ...], "names"?: [...], "period"?: 1200}` stores an
  imported or edited tuning inside the song. `period` is the repeat interval in cents (default an octave).
- `"samplers": [{"id": "s1", "name", "attack", "release", "oneShot", "zones": [{"file", "root", "lo", "hi",
  "vlo", "vhi", "gain"}]}]`. `root` is a MIDI note number (fractional = cents), `lo`/`hi` the key range,
  `vlo`/`vhi` the velocity range (1 to 127). Zone files are WAVs inside the zip, under `samples/`.
  A track plays a sampler with `"inst": "sampler:s1"`.

Audio clips may carry `fin` and `fout`: fade-in and fade-out lengths in beats (equal-power curves; left out when 0).

Instrument tracks may carry `"regions": [{"t": start beat, "len": beats, "name": "Verse riff"}]`, named parts of their
notes. A crossfade is stored as two overlapping clips with the left clip's `fout` and the right clip's `fin` equal to
the overlap.

Tracks may carry `"lyricsLanguage": "es"` (the language their lyrics were typed in: id, jv, su, ms, tl, es,
it, ja, en) and, for a track made by Speak Text, `"speech": {"text", "language", "voice", "rate", "pitch",
"expression"}`. Speech from a natural voice has `"engine": "natural"`, a voice id such as `"woman-1"` and no `expression`. Lyric syllables are stored respelled (as sung), so older builds sing them the same way.

A clip edited in the Pitch Editor keeps `unedited` (the pool file it was rendered from) and `noteEdits`: one object
per changed note, `{"at": seconds into the file, "cents", "flatten", "vibrato", "db", "move"?, "stretch"?}`, where
`move` starts the note that many seconds later (negative = earlier) and `stretch` makes it longer (negative = shorter).
`"voice": {"formant": semitones, "cents": pitch}` is the whole clip's formant and pitch shift (left out when both are 0).
