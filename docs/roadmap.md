# Roadmap

| Phase | Scope | Status |
|---|---|---|
| 0 | Repo, core tuning + DSP, hello-audio app, CI for Windows/macOS/Linux | Done |
| 1 | Core DAW: transport, tracks, regions, piano roll, mixer, recording, musical typing, draw music, undo, .ohm save/load | Done (1b added draw music, MIDI keyboards, selection, velocity lane, count-in, autosave) |
| 2 | Instruments: sampler, synth engines, physical modelling for gamelan, tuning engine in every instrument, content packs | 2a done: physical models, gamelan tunings + Scala, sampler. 2b done: ensemble player (peking, bonang, imbal, kotekan, colotomy). 2c done: synth engines (analog, FM, wavetable, additive, granular), Capture Anything, content backlog (docs/content-backlog.md). Next: sampled content packs and the pack downloader |
| 3 | Vocals: recording, comping, Vocal Fix (microtonal aware), text-to-singing styles | 3a done: Vocal Fix in the song's tuning (natural to hard), harmony, double. 3b done: text-to-singing from lyrics (Indonesian spelling) with Pop, Sinden, Dangdut, Mawwal, Choir and Dalang styles. 3c done: take lanes with quick-swipe comping and Best Takes, note-based pitch editor (pitch, drift, vibrato, level), vocal clean-up (noise, de-esser, breaths, plosives, mouth clicks). Next: timing editing and alignment to a guide vocal, formant and gender shift, text-to-speech, more languages and neural voices |
| 4 | Effects, modulators, amp rig (hardware-style UI, neural captures, IR cabs) | 4a done: per-track effect chains with 17 effects under plain names, 8 amp models, 6 cabinets with 3 mic positions, tempo-synced delays, 12 chain presets, a shared reverb send, and the Effects tab with pedals. 4b done: 10 mixing and mastering effects, compressor characters, master chain with a LUFS meter, LFO and envelope-follower modulators on any effect knob, MIDI learn, Mix and Master presets. 4c done: Rig view (pedalboard, amp head on its cabinet, glowing cables, effects loop), IR Cabinet with built-in and user IRs, Convolution Reverb with 8 spaces and user IRs (saved in the .ohm), low-latency partitioned convolution, tuner with scale steps. Later: amp captures (neural), rack view |
| 5 | AI composer, auto-arrange, autocorrection, mix and master assistants | 5a done: AI Compose from a prompt (English or Indonesian), 13 genres including gamelan Jawa, Bali, degung, raga and maqam, sections with chords, session players, Hybrid (locked tracks kept), regenerate a section or a part. 5b done: Assistant tab with natural-language commands (English and Indonesian), smart quantize and humanize, wrong notes against the chords, chord detection and reharmonization, mix assistant (levels by role, low cuts, compression, masking) and master assistant (Spotify, Apple Music, YouTube, TikTok, CD, Club with true peak) |
| 6 | iPad, Android tablet, phone layouts | |
| 7 | Export (WAV/MP3/FLAC/stems/MIDI/GarageBand package), installers, auto-update | |

Phase 1b (done): draw music, MIDI keyboard input, note selection and copy/paste, velocity lane, track
reordering, count-in, autosave. Still open from phase 1: region editing in the arrange view (split,
move and copy clips), which comes with phase 2.

The browser prototype already demonstrates parts of phases 1 to 5 and is the reference for UI behaviour.
