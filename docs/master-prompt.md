# OHMPACKS — Master Prompt for an AI-Assisted DAW

> **How to use this file**
> 1. Paste **Part A (Master Context)** at the start of every session with your AI coding tool (Claude Code, Cursor, etc.). It is the "constitution" of the project.
> 2. Then paste **one phase prompt from Part B** at a time, in order. Do not ask for everything at once: a DAW of this scope is a multi-month project, and phase-by-phase work gives far more accurate results.
> 3. After each phase, run the app, check the acceptance criteria, and only then move to the next phase.
> 4. Part C lists honest constraints (GarageBand, amp-modeling quality, licensing) so the AI does not promise impossible things.

---

## PART A — MASTER CONTEXT (paste at the start of every session)

```
You are a senior audio software architect and product engineer. Together we are building
OHMPACKS, a professional, cross-platform Digital Audio Workstation (DAW) that is as easy to use
as Apple GarageBand but has pro-level depth, made approachable by AI assistance.

PRODUCT VISION
- "Pro spec, easy to use, guided by AI." A beginner can make a full song in minutes;
  a professional never hits a ceiling.
- Unique identity: the world's richest library of Indonesian traditional instruments and vocal
  styles, plus international ethnic instruments, plus "found sound" ensembles (water, wind,
  glass, stone, etc.), all playable, tunable to their native tuning systems, and usable by AI.

LANGUAGE RULE
- All UI text, menus, navigation, tooltips, and documentation are in English.
- EXCEPTION: names of traditional / ethnic instruments, ensembles, scales, and vocal styles keep
  their original names (e.g. "Saron", "Bonang", "Kendang", "Sasando", "Sinden", "Pelog",
  "Slendro", "Gamelan Degung", "Oud", "Maqam Hijaz", "Shakuhachi", "Raga Yaman").
  Show a short English description next to the original name (e.g. "Saron — metallophone, Javanese gamelan").
- Effects, modulation and amp-rig modules use plain, generic DAW names: Delay, Reverb, Chorus,
  Flanger, Phaser, Tremolo, Vibrato, Overdrive, Distortion, Fuzz, Compressor, EQ, Gate, Wah,
  Pitch Shifter, Auto Pan, Amp, Cabinet. No branded or invented names for effects.
- The same applies to everything else that is not a traditional instrument, scale or vocal
  style: amp models, cabinets, mics, presets, modules and panels get descriptive generic names
  (e.g. "Clean Amp", "Crunch Amp", "British Crunch", "High Gain Amp", "Bass Amp", "Cabinet 2x12",
  "Dynamic Mic", "Plate Reverb", "Tape Delay"). No invented brand-style names.

TARGET PLATFORMS
- Desktop standalone apps: Windows 10/11 (x64 + ARM64) and macOS 12+ (Apple Silicon + Intel),
  distributed as signed installers (.exe/.msi for Windows, notarized .dmg/.pkg for macOS).
- Tablet: iPadOS and Android tablets (touch-first layout).
- Mobile: iOS and Android phones (simplified layout, same project format).
- Projects sync across all devices.

RECOMMENDED TECH STACK (propose changes only with clear justification)
- Audio engine & DSP: C++20 with JUCE 8 (cross-platform audio I/O, plugin hosting, plugin formats).
  Real-time safe code only on the audio thread: no allocation, no locks, no I/O.
- Audio drivers: ASIO / WASAPI (Windows), Core Audio (macOS/iOS), AAudio/Oboe (Android).
- Plugin hosting: VST3, AU (macOS), CLAP. OHMPACKS's own effects/instruments are also exported
  as VST3/AU/CLAP plugins so they can be used in other DAWs (including GarageBand via AU).
- UI: JUCE 8 WebView UI with React + TypeScript (one UI codebase for desktop/tablet/mobile),
  GPU-accelerated canvas (WebGL) for waveforms, meters, and the timeline. Alternative: native JUCE
  components if WebView latency is not acceptable — benchmark and decide in Phase 0.
- AI inference: on-device first (ONNX Runtime with CoreML / DirectML / NNAPI acceleration) so
  the app works offline; optional cloud inference for heavy models (music generation,
  high-quality singing synthesis) behind a clean "AI Service" interface.
- Project format: ".ohm" = a zip container with a versioned JSON project manifest + audio files
  + MIDI + presets. Fully documented, forward/backward compatible, autosaved.
- Testing: unit tests for DSP (null tests, frequency response, aliasing), integration tests for
  the engine, UI tests, and audio-thread performance tests in CI on all platforms.

NON-NEGOTIABLE QUALITY TARGETS
- Round-trip latency ≤ 10 ms at 128 samples buffer on a mid-range machine.
- Sample rates 44.1–192 kHz, 32-bit float internal, 64-bit summing on the mix bus.
- No clicks/pops on parameter changes (smoothing everywhere), oversampling options on non-linear DSP.
- Autosave every 60 s, crash recovery, unlimited undo/redo with history panel.
- 60 fps UI, dark and light themes, accessible (keyboard navigation, screen reader labels,
  scalable UI 75–200%, color-blind safe meters).

DESIGN LANGUAGE
- Ease of use like GarageBand: big friendly track headers, colorful regions, a library panel on the
  left, smart controls at the bottom, and an editor that opens on double-click.
- Effects and amp screens are photo-realistic, skeuomorphic "hardware" (see Phase 4 for the visual
  reference description). Everything else is clean, flat, modern.
- Do NOT copy any brand names, logos, or trade dress of real products. Every device gets an
  original OHMPACKS name and original artwork. Descriptions may say "inspired by classic British
  high-gain amps" but never use trademarks.

WORKING RULES FOR YOU (the AI)
- Work in phases. At the start of a phase, restate the scope, propose the file/module structure,
  and list risks. At the end, list what was built, how to test it, and known gaps.
- Write production code, not pseudo-code. Include tests. Keep modules small and documented.
- When a requirement is technically unrealistic, say so and propose the closest achievable solution.
- Never block the audio thread. Never ship placeholder audio content as if it were final.
```

---

## PART B — PHASE PROMPTS (use one at a time, in order)

### Phase 0 — Architecture & Foundations

```
PHASE 0: Set up the OHMPACKS repository and architecture.

Deliver:
1. Monorepo structure: /engine (C++/JUCE), /ui (React+TS), /ai (model interfaces + runtimes),
   /content (instrument & loop manifests), /plugins (VST3/AU/CLAP builds), /apps (desktop,
   ios, android shells), /docs, /tests.
2. Architecture document: audio graph, threading model, message bus between UI and engine,
   project model (tracks, regions, clips, automation, tempo map, key/scale map, tuning map),
   undo system (command pattern), plugin host, content/sample streaming, AI service interface.
3. The ".ohm" project format spec (JSON schema v1) with versioning and migration strategy.
4. Build + CI for Windows, macOS, iOS, Android; code signing placeholders; crash reporting.
5. A "hello audio" milestone: app opens, selects audio device, plays a sine wave through
   a gain fader with a level meter, on desktop and iPad.
6. Benchmark WebView UI vs native JUCE UI for meter/waveform performance and recommend one.

Acceptance: builds green on all platforms, sine plays with no dropouts at 64/128/256 buffers.
```

### Phase 1 — Core DAW (record, edit, mix)

```
PHASE 1: Build the core DAW.

Main window (GarageBand-like layout):
- Top: Control bar (transport: play, stop, record, loop/cycle, rewind/forward, metronome,
  count-in, tempo + tap tempo, time signature, key, LCD display bars/beats or time, master volume,
  CPU meter, "AI Assistant" button).
- Left: Library panel (instruments, patches, loops, samples, presets) with search and tags.
- Center: Tracks area (timeline) with track headers (name, icon, color, mute, solo, record arm,
  input monitor, lock, freeze), regions, markers/arrangement track (Intro, Verse, Chorus...).
- Bottom: Smart Controls (simple knobs per track) and Editors (Piano Roll, Audio Editor,
  Step Sequencer, Drum Editor, Score/Notation view, Automation).
- Right: Inspector / Mixer toggle; full Mixer window with channel strips, sends, buses,
  groups, VCA, insert slots, sidechain routing, pan (stereo + surround), meters (peak, RMS, LUFS).

Track types: Audio, Software Instrument (MIDI), Drummer/Session Player (AI), Ensemble/Found Sound,
Vocal, Bus/Aux, Folder, Video (for scoring).

Editing: split, join, trim, fade, crossfade, slip, time-stretch (élastique-quality target; use a
licensed or open algorithm like Rubber Band), pitch-shift, reverse, quantize (strength, swing,
groove templates), comping (take lanes with swipe comping), loop regions, tempo map with
ramps, key/scale changes, markers, snap/grid, zoom, multi-select, nudge.

MIDI: piano roll with velocity, CC, pitch bend, MPE, note expression; MIDI learn; any MIDI
controller; scale-lock and chord-mode; microtonal per-note tuning (needed for ethnic scales).

Musical Typing & drawing music:
- Musical Typing: computer keyboard plays notes (A-S-D-F row = white keys, W-E-T-Y-U = black
  keys, Z/X = octave, C/V = velocity), plus a mode that maps keys to scale degrees of the current
  scale (incl. Pelog/Slendro/Maqam), and a drum-pad mode.
- Draw Music: draw a melody line with mouse/pen/finger on a canvas; OHMPACKS converts the curve
  to notes snapped to the current key, scale and rhythm grid (adjustable snap strength).
- Hum/Sing-to-MIDI and Tap-to-Rhythm.

Recording: multi-track, punch in/out, loop recording into takes, pre-roll/count-in,
input monitoring with low-latency path, built-in tuner, metronome with custom sounds
(including Kendang, Gong, and Tabla click options).

Acceptance: record 8 audio tracks + 8 MIDI tracks at 48 kHz/128 buffer without dropouts;
full undo; project save/load round-trip is lossless.
```

### Phase 2 — Instruments & Sound Library

```
PHASE 2: Build the instrument engine and the content library.

Engines:
- Multi-sampler (round robins, velocity layers, release triggers, legato/portamento,
  key-switches for articulations), disk streaming, compressed lossless sample storage.
- Synth engines: subtractive, wavetable, FM, granular, additive, physical modeling
  (plucked strings, struck bars/metallophones, blown pipes, membranes) — physical
  modeling is important for gamelan bars, gongs and bamboo.
- Tuning system engine: every instrument can use 12-TET or a custom tuning, including
  Pelog, Slendro (with per-ensemble tuning variants because every gamelan set is tuned
  differently), Maqam (quarter tones), Turkish 53-TET (Makam), Indian 22-Shruti / Raga,
  Chinese pentatonic, Japanese scales (In, Yo, Hirajoshi), Scala (.scl/.kbm) import.
- Ensemble player: a whole gamelan or orchestra section as one track with smart
  interlocking patterns (e.g., Balinese kotekan, Javanese imbal, bonang pipilan).

Library categories (each item: original name + English description + region + tuning + tags):

A. General instruments
- Keys: grand/upright piano, electric pianos, organs, clavinet, harpsichord, celesta, accordion.
- Guitars: acoustic (steel/nylon), electric (single-coil, humbucker, semi-hollow),
  12-string, resonator, pedal steel, ukulele, banjo, mandolin.
- Bass: electric (finger/pick/slap), fretless, upright, synth bass, 808.
- Drums & percussion: acoustic kits (rock, jazz, funk, vintage), electronic kits
  (808, 909, Linn-style, trap, EDM), orchestral percussion, Latin percussion.
- Synths: leads, pads, plucks, arps, basses, FX, textures.
- Orchestral: strings, brass, woodwinds, choir, harp, timpani.
- World pop: steel pan, marimba, vibraphone, kalimba, handpan.

B. Indonesian traditional instruments (cover every region; minimum list):
- Java (Jawa): full Gamelan Jawa in Pelog & Slendro — Gong Ageng, Gong Suwukan, Kempul,
  Kenong, Ketuk, Kempyang, Bonang Barung, Bonang Panerus, Saron Demung, Saron Barung,
  Saron Peking, Slenthem, Gender Barung, Gender Panerus, Gambang, Kendang (Ageng, Ciblon,
  Ketipung), Bedhug, Rebab, Siter, Celempung, Suling Jawa; plus Campursari and Keroncong sets
  (cuk, cak, cello pizzicato, flute).
- Sunda: Kacapi (Indung, Rincik), Suling Sunda, Tarawangsa, Jentreng, Angklung, Calung,
  Kendang Sunda, Gamelan Degung (Bonang, Saron, Jengglong, Goong), Karinding, Celempung Sunda.
- Bali: Gamelan Gong Kebyar (Gangsa Pemade/Kantilan, Ugal, Jublag, Jegogan, Reyong,
  Trompong, Ceng-ceng, Kendang Bali, Gong), Gender Wayang, Rindik, Jegog (giant bamboo),
  Gamelan Semar Pegulingan, Gamelan Gambuh, Suling Bali, Genggong.
- Betawi & West: Gambang Kromong, Tanjidor, Tehyan, Rebana Biang.
- Sumatra: Talempong, Saluang, Rabab Pasisia, Gandang Tasa (Minang); Gordang Sambilan,
  Taganing, Garantung, Sarune, Hasapi (Batak); Serunai, Rapa'i, Geundrang (Aceh); Gambus,
  Accordion & Gendang Melayu (Riau); Serdam, Gamolan (Lampung).
- Kalimantan: Sape' (Dayak), Kledi, Gong Dayak, Gendang Panjang, Panting (Banjar), Kangkanong.
- Sulawesi: Kolintang (Minahasa), Gandrang & Puik-puik (Makassar), Kecapi Bugis, Pa'pompang &
  Pa'pelle (Toraja), Lalove (Kaili), Bas Bambu (Sangihe), Mbas & Gimba.
- Nusa Tenggara: Sasando (Rote), Gendang Beleq (Lombok), Foy Doa, Gong Waning (Flores),
  Ketadu Mara, Juk.
- Maluku: Tifa, Totobuang, Ukulele Ambon, Hawaiian steel (Maluku style), Fu (triton shell).
- Papua: Tifa Papua, Pikon, Triton/Fu, Yi (bamboo flute), Kecapi Mulut, Butshake (shaker).
- Pan-Indonesian: Angklung Padaeng (diatonic), Kentongan, Rebana, Kolintang, Bambu Gila props.

C. International ethnic instruments:
- Japan: Koto, Shamisen, Shakuhachi, Taiko (Odaiko, Shime), Biwa, Shinobue, Sho.
- China: Guzheng, Erhu, Pipa, Dizi, Yangqin, Suona, Sheng, Guqin, Chinese gongs/cymbals.
- Korea: Gayageum, Haegeum, Janggu, Daegeum, Kkwaenggwari.
- Southeast Asia: Thai Ranat, Khim, Khene (Laos), Vietnamese Dan Bau, Dan Tranh, Kulintang
  (Philippines), Malaysian Gambus & Kompang.
- India & South Asia: Sitar, Sarod, Veena, Sarangi, Santoor, Tabla, Mridangam, Dholak,
  Bansuri, Shehnai, Harmonium, Tanpura, Ghatam, Kanjira.
- Arabic & Middle East: Oud, Qanun, Ney, Riq, Darbuka, Daf, Mizmar, Rebab, Bendir.
- Turkey: Bağlama/Saz, Kanun, Kemençe, Ney, Zurna, Davul, Kudüm.
- Persia & Central Asia: Santur, Tar, Setar, Kamancheh, Tombak, Duduk (Armenia),
  Dombra, Morin Khuur (Mongolia), Rubab.
- Nordic & Celtic: Nyckelharpa, Hardanger Fiddle, Kantele, Lur, Bodhrán, Tin Whistle,
  Uilleann Pipes, Great Highland Bagpipe, Celtic Harp.
- Africa: Kora, Djembe, Dundun, Talking Drum, Balafon, Mbira, Ngoni, Udu, Shekere, Krar, Masenqo.
- Americas & Oceania: Charango, Quena, Pan Flute (Zampoña), Cajón, Berimbau, Cuíca,
  Steelpan, Didgeridoo, Native American Flute, Hawaiian Slack-key & Ukulele.
- Europe folk: Hurdy-gurdy, Bouzouki, Balalaika, Domra, Cimbalom, Flamenco guitar,
  Portuguese guitar, Accordion (Musette), Alphorn.

D. Found Sound / Nature Ensembles (playable, pitched where possible, with ensemble patterns):
- Water: single drops, drip rhythms, drops in bowls/glasses (pitched), rain on roof/leaves/
  umbrella/zinc, river, waterfall, ocean waves, bubbles, splashes, water pouring, ice cubes.
- Air: wind gusts, wind through bamboo, whistling bottles (pitched), breath, whisper,
  sighs, blowing over glass rims, wind chimes, bullroarer.
- Kitchen & glass: plates, bowls, glasses (rubbed glass harp, struck glass), wine glasses
  tuned to scales, cutlery, pots & pans, woks, bottles (blown/struck), cups, jars, kettles.
- Earth & stone: stones clicked, pebbles, lithophone stones, sand shakers, gravel steps, clay pots.
- Wood & plants: wood blocks, logs, branches, coconut shells, bamboo stamping tubes,
  leaves, seed pods, dry grass, paper, cardboard.
- Metal: pipes, chains, keys, coins, tin cans, sheet metal thunder, springs, bicycle bells, zinc roof.
- Body & voice: claps, snaps, thigh slaps, chest beats, foot stomps, beatbox, Kecak-style chants.
- Animals & nature ambience: birds, crickets (jangkrik), frogs, cicadas, rainforest night, rooster.
- Urban & mechanical: typing, clocks, old machines, train rhythms, market (pasar) ambience.
- Spiritual & resonance: singing bowls, temple bells, gongs, Tibetan bowls, crystal bowls.
- "Capture Anything": record any object with the mic → OHMPACKS auto-detects pitch, trims,
  creates velocity layers and maps it into a playable instrument in one click.

E. Extra content (suggested):
- Loops library: 10,000+ royalty-free loops tagged by genre, BPM, key, mood, instrument,
  region — auto-stretch to project tempo and transpose to project key/scale.
- Genres covered: Pop, Rock, Metal, Jazz, Blues, R&B, Hip-hop, Trap, EDM (House, Techno,
  Dubstep, Future Bass), Lo-fi, Ambient, Cinematic, Orchestral, Reggae, Latin, Afrobeats,
  Amapiano, K-pop, J-pop, City Pop, Bollywood, Arabic Pop, Turkish Pop, Dangdut, Koplo,
  Keroncong, Campursari, Jaipongan, Pop Sunda, Gamelan Contemporary, Kecak, Pop Minang,
  Pop Batak, Qasidah, Nasyid, Gospel, Country, Folk, Funk, Disco, Ethnic Fusion.
- Sample browser with waveform preview, key/BPM detection, "similar sounds" AI search.
- Content is downloadable in packs (base install small, packs on demand).

Acceptance: at least one fully playable, correctly tuned instrument from each category,
a working tuning engine with Pelog/Slendro/Maqam, and a working "Capture Anything" flow.
List all remaining content as a production backlog with recording requirements.
```

### Phase 3 — Vocals: recording, correction, text-to-singing & speech

```
PHASE 3: Build the vocal suite.

Recording & editing:
- Vocal track preset with input chain, low-latency monitoring with reverb, take lanes and
  quick-swipe comping, breath detection and level control, de-esser, plosive remover,
  noise/room reduction, mouth-click removal.

Vocal correction ("Vocal Fix"):
- Automatic pitch correction from natural to hard-tune effect, scale-aware (incl. Pelog,
  Slendro, Maqam, Raga microtones — so Sinden or Arabic ornaments are NOT flattened to 12-TET).
- Graphical note-based pitch & timing editor (blobs per note: pitch, drift, vibrato,
  formant, amplitude, timing).
- Auto timing alignment to grid or to a guide vocal (doubles/harmonies).
- Harmony generator (2–4 voices, scale-aware), doubler, formant shift, gender/age shift.

AI singing & speech:
- Text-to-Singing: user types lyrics + draws or imports melody (or lets AI compose it),
  chooses language, voice and style; renders a natural singing vocal with controllable
  vibrato, breathiness, ornament intensity, dynamics, and phoneme timing.
- Text-to-Speech / Narration: for intros, spoken word, dalang narration, podcasts.
- Languages: English, Bahasa Indonesia, Javanese, Sundanese, Balinese, Minang, Batak, Malay,
  Arabic, Hindi, Urdu, Tamil, Japanese, Mandarin, Korean, Turkish, Spanish, Portuguese, French.
- Vocal styles (each with dedicated models and ornament rules):
  Pop, R&B/Soul (runs and melisma), Rock, Metal (growl/scream as effects), Jazz (scat),
  Gospel, Opera/Classical, Musical Theatre, Country, Folk, Rap/Hip-hop flow, K-pop, J-pop,
  Enka, Chinese Opera, Mandopop; Dangdut (cengkok), Keroncong, Campursari,
  Sinden (Javanese female gamelan vocal with luk/gregel ornaments), Gerong (male chorus),
  Dalang (puppet-master narration + suluk/pathetan chant), Tembang Sunda Cianjuran,
  Kawih, Jaipongan, Kidung & Kecak (Bali), Pop Minang, Batak, Qasidah, Nasyid/Nasheed,
  Arabic Tarab with Maqam ornaments, Mawwal, Indian Hindustani (khayal, gamak, meend),
  Carnatic, Bollywood playback, Qawwali, Ghazal, Turkish Makam vocal, Flamenco cante,
  Fado, Mongolian throat singing (khoomei), Yodel, African call-and-response,
  Gregorian chant, Choir (SATB, generative).
- Voice library: original synthetic voices only. User voice models ("My Voice") only from the
  user's own consented recordings with a verification step. No cloning of other people's voices.

Acceptance: record and comp a vocal, auto-correct it in Pelog without flattening ornaments,
render 30 s of Text-to-Singing in Indonesian Pop and Sinden styles.
```

### Phase 4 — Effects, Modulators & Amp Simulator

```
PHASE 4: Build the effects suite and the amp/guitar rig.

Visual reference — UI/UX ONLY for the Amp Simulator and the Effects/Modulation screens
(attached reference images show layout and look-and-feel only; do not copy brands, logos,
device names or exact artwork, and they do not define the sound or the feature list).
Apply the same hardware-style look to modulation effects (chorus, flanger, phaser, tremolo,
vibe, rotary) and to the Modulators panel (LFO/envelope shown as glowing hardware modules
with patch-cable style assignment lines). The rest of the DAW keeps the clean GarageBand-like UI.
- Pedalboard view: photo-realistic stompboxes on a wooden floor, real knobs, footswitches,
  LEDs, cables; each pedal has its own color and character; labels under each pedal with
  power button and preset arrows.
- Amp view: full-size amp head/combo faceplate with tolex texture, glowing power/standby
  switches and tactile knobs (Presence, Bass, Middle, Treble, Master, Pre-amp).
- Signal Chain view (below the gear): a horizontal flow diagram — Input → tuner/DI → pedals →
  splitter → parallel amp A / amp B → cabinets/mics → mixer → output — with glowing colored
  cables, drag-and-drop reordering, split/merge for parallel chains, and wet/dry routing.
- Rig view (amp-on-top layout): one or two amp heads side by side at the top (vintage tweed
  and orange tolex looks, chicken-head knobs: Gain, Bass, Middle, Treble, Presence, Master),
  and a dark pedalboard grid below holding 2 rows of pedals in many shapes (classic box,
  round "fuzz face" style, 3-knob stack, graphic-EQ sliders), connected by visible patch
  cables between pedals.
- Amp + Cabinet view: amp and speaker cabinet shown in a room, a full-width control panel
  per channel (Normal / Vibrato channels, Bright switch, input jacks with a plug-in cable,
  Reverb, Speed, Intensity), and a pedal strip at the bottom with numbered slots 1–8 and the
  pedal name under each slot; Amp and Cabinet selectors in the top bar.
- Rack view: a vertical stack of colored hardware modules (amp, cabinet, delay, EQ) with a
  compact "Signal Flow" sidebar showing the module order; also a multi-window "pro" mode where
  pedalboard, amp, rack and a pedal close-up (e.g. wah) can be open at the same time.
- Right-click / MIDI Learn on any knob or footswitch (assign to MIDI controller or expression pedal).
- Gear Browser (right side): search, filter by Type (amps, cabs, pedals, rack, mics) and
  Collection, thumbnails of each device, drag into the chain.
- Bottom bar: input/output meters, tuner, preset slots 1–8, tempo/tap, BPM sync, looper.

Amp & guitar rig (target: sound and feel indistinguishable in blind tests from top hardware
modelers):
- Hybrid modeling: (a) component-level / white-box DSP models of preamp tubes, tone stacks,
  power amp, sag, output transformer, speaker interaction; (b) neural "Capture" models trained
  from real amps (user can capture their own amp with a reamp workflow, like a profiler);
  (c) IR-based cabinets with mic choice and placement (distance, angle, room), dual-mic blend,
  user IR loader.
- Amps: 40+ original models covering clean American, British crunch, British high-gain,
  modern high-gain, boutique, bass amps, acoustic amps, and Indonesian-scene favorites.
  Each is named by its sound, generically ("Clean Amp", "British Crunch", "Modern High Gain").
- Stomps: overdrive, distortion, fuzz, boost, compressor, noise gate, wah, envelope filter,
  octaver, pitch shifter, harmonizer, whammy-style, chorus, flanger, phaser, tremolo, vibe,
  rotary, delays (tape, analog, digital, ping-pong, reverse), reverbs (spring, plate, hall,
  room, shimmer), looper, EQ, volume pedal, tuner, synth guitar, acoustic simulator.
- Also for bass, vocals, keys and ethnic instruments (e.g., Sape' or Kacapi through an amp).
- Low latency (< 3 ms added), oversampling, 64-bit DSP, CPU-efficient "Eco" mode.

Mixing & mastering effects (studio):
- Dynamics: compressors (VCA, FET, Opto, Vari-Mu, multiband), limiter, expander, gate,
  transient shaper, de-esser, dynamic EQ.
- EQ: parametric, linear-phase, vintage-style (passive tube EQ, console-style), graphic, tilt.
- Space: algorithmic reverb, convolution reverb with IR library (including recorded spaces
  like a Javanese pendopo, Balinese temple courtyard, cave, cathedral), delays, echoes.
- Modulation: chorus, ensemble, flanger, phaser, tremolo, auto-pan, rotary, ring mod, vocoder.
- Distortion & color: saturation (tape, tube, transistor), bitcrusher, exciter, waveshaper.
- Creative: granular, stutter/glitch, filter sweeps, reverse, freeze, pitch, formant, spectral.
- Utility: gain, phase, stereo width, mid/side, analyzer, LUFS meter, correlation, tuner.
- Spatial: binaural / Dolby Atmos panner and renderer.

Modulators (assignable to any parameter of any device):
- LFOs (multi-shape, tempo-sync), step sequencer modulator, envelope generator,
  envelope follower, random/sample & hold, MIDI/MPE, macro knobs, XY pads,
  sidechain modulation, and "AI Motion" (learns movement from a reference audio).

Acceptance: a full guitar chain plays live with < 10 ms total round-trip latency;
null/aliasing tests pass; all effects have presets and A/B comparison.
```

### Phase 5 — AI Composer, Auto-Arrange & Autocorrection

```
PHASE 5: Build the AI layer.

Three creation modes, switchable at any time on any track or section:
1. Manual — the user does everything; AI is silent.
2. Assist (Co-pilot) — the user plays/writes; AI suggests chords, next phrases,
   fills, countermelodies, drum variations, and mix moves; user accepts with one click.
3. Auto — AI generates a full arrangement from a prompt.
4. Hybrid — user locks the parts they made; AI fills/re-arranges only the unlocked parts.

AI Auto-Arrange (music generation):
- Prompt input: text ("Dangdut koplo, 140 BPM, sad lyrics, kendang and suling lead"),
  plus controls for genre, sub-genre, mood, tempo, key, scale/tuning, length, structure,
  instruments, energy curve, and reference audio upload ("make it feel like this").
- Output is EDITABLE: separate MIDI tracks and audio stems per instrument, with an
  arrangement track (Intro/Verse/Chorus/Bridge/Outro), never a single locked mixdown.
- Genre-aware rules for traditional music: correct gamelan structures (gongan, kenongan,
  irama levels, balungan → elaboration), Balinese kotekan interlocking, Sundanese degung
  forms, Indian raga/tala rules, Arabic maqam/iqa' rhythms, Turkish usul.
- Session Players (AI virtual musicians): Drummer, Bassist, Keyboardist, Guitarist,
  Kendang player, Gamelan ensemble, Tabla player, Orchestra — each follows the song,
  with controls for complexity, loudness, swing, fills, and feel.
- Regenerate per section, per bar, or per instrument; variations; "continue from here".

Autocorrection:
- Timing: smart quantize that keeps human feel; humanize.
- Pitch: wrong-note detection against key/scale/chord (with microtonal awareness).
- Harmony: chord detection and suggestions; reharmonization options.
- Audio: audio-to-MIDI (polyphonic), stem separation (vocals, drums, bass, other),
  noise/hum removal, click repair, tempo detection & beat mapping of free-played recordings.
- Mix Assistant: auto gain staging, auto EQ/compression suggestions per track, masking
  detection, balance by reference track.
- Master Assistant: one-click mastering with genre and platform targets
  (Spotify, Apple Music, YouTube, TikTok, CD, Club), LUFS/true-peak compliant.

Other AI helpers:
- Lyric Assistant (multi-language, rhyme, syllable count fitted to melody).
- Natural-language commands: "make the chorus louder", "add a gong on every 4th bar",
  "change the scale to Pelog Barang".
- AI Tutor: explains what it did and teaches music theory (including gamelan theory).

Ethics & licensing: train only on licensed / owned / public-domain material; tag every
AI-generated region; user owns their output; clear privacy controls; offline mode.

Acceptance: prompt → editable 2-minute multi-track arrangement in < 60 s (cloud) for
at least: Pop, EDM, Dangdut, Gamelan Jawa (Pelog), Arabic Maqam. Hybrid mode respects locks.
```

### Phase 6 — Tablet & Mobile

```
PHASE 6: Build the touch versions.

- iPad / Android tablet: near-full feature set with touch-first layout; Apple Pencil/stylus
  for Draw Music and automation; split view; external MIDI keyboards and audio interfaces;
  AUv3 hosting on iPad.
- Phone: simplified "Sketch" layout — Touch Instruments, Live Loops grid (clip launcher),
  quick vocal recording with Vocal Fix, AI Auto-Arrange, export and share.
- Touch Instruments: keyboard with scale lock, chord strips, smart guitar/strum, drum pads,
  gamelan touch panel (tap bars, damp with second finger), kendang pads, angklung shake
  (accelerometer), sasando strings, suling with breath/mic sensing, tabla pads,
  oud/sitar strings with slide.
- Same ".ohm" project format; cloud sync with conflict resolution; start on phone, finish on desktop.

Acceptance: a project made on phone opens and plays identically on desktop.
```

### Phase 7 — Export, Interoperability, Packaging & Distribution

```
PHASE 7: Export, interoperability, and release.

Export formats:
- Audio: WAV (16/24/32-bit float, 44.1–192 kHz), AIFF, FLAC, ALAC, MP3 (CBR/VBR up to 320),
  AAC/M4A, OGG Vorbis, Opus; with dithering, normalization, and loudness targets.
- Stems: per track or per bus, with or without effects, aligned from bar 1.
- MIDI (.mid type 0/1), MusicXML (notation), Kepatihan notation export for gamelan (suggested),
  video with audio (MP4) for social media, ringtone, AAF/OMF for other DAWs (stretch goal).
- Spatial: Dolby Atmos ADM BWF (stretch goal), binaural.
- Share: direct upload links (SoundCloud, YouTube, etc.), embedded metadata (title, artist,
  ISRC, artwork, lyrics).

GarageBand compatibility (be honest — see Part C):
- "Export for GarageBand" creates a folder package: tempo-aligned stems (WAV), MIDI files
  per instrument track, and a readme with tempo/key — ready to drag into GarageBand.
- Import from GarageBand: import exported audio/MIDI; attempt best-effort import of .band
  packages (audio files + MIDI regions) where technically possible, clearly labelled experimental.
- OHMPACKS instruments & effects available as Audio Unit plugins inside GarageBand/Logic.

Packaging:
- Windows: signed .exe/.msi installer, ASIO support, auto-update.
- macOS: universal binary, signed + notarized .dmg/.pkg, auto-update (Sparkle or similar).
- iOS/iPadOS: App Store; Android: Google Play.
- Content Manager: download/update sound packs, choose install location, offline cache.
- Licensing & accounts: optional sign-in, offline activation, free tier + Pro tier (suggested).

Acceptance: clean install on fresh Windows and macOS machines; every export format verified
by re-import; "Export for GarageBand" package opens correctly in GarageBand.
```

---

## PART C — HONEST CONSTRAINTS (keep these in mind; the AI should too)

1. **GarageBand project files (.band) are a closed Apple format.** No third-party app can reliably write a native .band project. The realistic, reliable route is the "Export for GarageBand" package (stems + MIDI + tempo) plus OHMPACKS plugins in AU format inside GarageBand. This gets you 95% of the result.
2. **Amp quality like top hardware modelers** is achievable but needs dedicated DSP engineers, real amps to measure/capture, and blind listening tests. The prompt targets it; reaching it takes time and specialists.
3. **Sound library = recording work, not just code.** Authentic Indonesian and world instruments need real recordings of real players (multi-velocity, round robins, tuned per ensemble). Plan sessions with local musicians and studios, and get proper licenses/consent. Gamelan sets are each tuned uniquely; record and label each set.
4. **AI music and singing models** need licensed training data and serious GPU budget. Start with a cloud service behind the "AI Service" interface; move to on-device models later.
5. **Voice cloning** only with the voice owner's consent. Do not imitate real famous singers.
6. **Trademarks:** do not use names or logos of Fractal, Kemper, AmpliTube, Guitar Rig, GarageBand, etc. in the product. Use original names and art.
7. **Scope:** the full vision is a multi-year product for a team. A realistic first release (MVP) = Phase 0 + 1 + a slice of 2 (general + Javanese/Sundanese/Balinese instruments) + Phase 4 basics + Phase 5 Assist mode + Phase 7 export on desktop. Add the rest in later versions.

---

## PART D — EXTRA SUGGESTIONS ADDED BEYOND YOUR ORIGINAL SPEC

These are already woven into the phases above; listed here so you can review/remove them:
- Microtonal tuning engine (Pelog, Slendro, Maqam, Raga, Makam, Scala import) — essential for authentic ethnic music.
- "Capture Anything" (record any object → playable instrument).
- Hybrid AI mode with locked parts; AI Session Players including Kendang and Gamelan ensemble.
- Mix Assistant + Master Assistant with streaming-platform loudness targets.
- Stem separation, audio-to-MIDI, hum-to-MIDI, Draw Music.
- Live Loops / clip launcher for performance and phone sketching.
- Notation/Score view and Kepatihan (gamelan) notation export.
- Video track for scoring and social-media video export.
- Dolby Atmos / binaural spatial audio.
- OHMPACKS effects/instruments as VST3/AU/CLAP plugins usable in other DAWs.
- Cloud sync, version history, crash recovery, collaboration (stretch goal: real-time co-editing).
- AI Tutor that teaches music theory and gamelan theory.
- Convolution IRs of Indonesian spaces (pendopo, temple courtyard).
- Accessibility, scalable UI, dark/light themes, keyboard shortcuts, MIDI learn.
- Monetization idea: free tier + Pro tier + paid sound-pack store (including packs by Indonesian artists).
