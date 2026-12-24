# OHMPACKS

An AI-assisted music production app (DAW) that is as easy as GarageBand, with pro depth and the
world's richest set of Indonesian traditional and world instruments, tuned in their own systems
(Pelog, Slendro, Maqam, Raga and more).

This repository is the native app: C++20 + JUCE 8, for Windows, macOS, and later iPad, Android and iPhone.
The browser prototype (v0.2) that shows the full product idea lives in `prototype/ohmpacks.html`.

## Download

Every build on GitHub Actions has the app under **Artifacts** (sign in to GitHub), and a `v*` tag
publishes the same files on the Releases page:

- Windows: `OHMPACKS-windows-setup.exe` (installer, opens `.ohm` songs) or `OHMPACKS-windows.zip` (the app with its `Sounds` folder, no install).
- macOS: `OHMPACKS-macos.dmg` (drag to Applications) or `OHMPACKS-macos.zip`. The app is not notarized
  yet, so right-click OHMPACKS.app > Open the first time.
- Linux: `OHMPACKS-linux-x86_64.AppImage` (chmod +x, then run) or `OHMPACKS-linux.tar.gz`.
- Android phones and tablets (Android 7 or newer): `OHMPACKS-android.apk`. Open it on the device and allow
  "Install unknown apps" for your browser or file manager when Android asks.
- iPhone and iPad (iOS 15 or newer): `OHMPACKS-ios-unsigned.ipa`. It is not signed with an Apple
  developer account yet, so install it with a sideloading tool (AltStore or Sideloadly), which signs it
  with your own Apple ID.

The app checks for a newer release once a day and offers the right installer (File > Check for
Updates...). On Windows (installed with the setup), macOS and the Linux AppImage, **Install and
Restart** downloads it, checks it against the SHA-256 checksum GitHub lists for the release, and
installs it when OHMPACKS closes (on macOS the new app's signature is checked too), then opens the new
version. Your song is saved first if it has changes. When the release has a **delta update** from your
version (CI makes one from the previous release on each v* tag), only that is downloaded: unchanged
files are kept, changed ones patched, and every rebuilt file is checked against the release before the
swap; a changed install falls back to the full installer. Phones, tablets and the Linux tar.gz get the
download page. Signed and notarized builds are set up with repository secrets: see
[docs/signing.md](docs/signing.md).

On phones and tablets the app fills the screen (phones get the Sketch layout, tablets the full one).
Saving and exporting write to the app's own Documents (on iPhone and iPad: Files > On My iPhone/iPad >
OHMPACKS) and then open the share sheet, so a song or mixdown can go to Files, Google Drive, AirDrop
or email. Open and Import read from Files, iCloud Drive or Google Drive. Unsaved work is autosaved when
the app goes to the background.

## Status: Phase 7c (in-app updates, signing, MP3)

What the desktop app does now:

- **Arrange view**: instrument and audio tracks, track colours, rename/duplicate/delete, mute, solo,
  volume, live meters. Ruler: click to move the playhead, drag to set the loop.
- **Region editing** in the arrange view: drag over the lanes to select a range on one or more tracks
  (click a clip to select it), drag it to move it (also to another track), Option/Alt-drag to copy,
  drag a clip's edge to trim. Edit menu or Ctrl/Cmd+X/C/V (paste at the playhead), Ctrl/Cmd+D
  (duplicate after), Ctrl/Cmd+T (split clips at the playhead), Ctrl/Cmd+A, Backspace; insert an empty
  bar, insert space or delete a range of time (everything after moves, sections and loop too).
- **Zoom and scroll** the arrange view: Zoom slider, Cmd/Ctrl + wheel or pinch (around the mouse),
  Cmd/Ctrl + / - / 0, Shift + wheel or sideways swipe and the scroll bar; the view follows the playhead.
- **Clip fades**: drag the dots on an audio clip's top corners, or use the clip menu's Fades.
- **Crossfades**: clip menu > Crossfade with the clip before or after (1/4 beat to 2 beats); the two
  clips overlap as far as their audio allows, with an equal-power crossfade.
- **Named regions** on instrument tracks: Edit > Name the Selection. Click a region's name tab to
  select it, drag it to move its notes (Alt copies), double-click to rename.
- **Transport**: play/stop (Space), rewind (Enter), record, loop, metronome, tempo, song length,
  bar.beat display.
- **Key and scale for the whole song**: Major, Minor, Pelog, Slendro, Maqam Hijaz/Rast, Raga Bhairav,
  Hirajoshi and more. Notes are stored as scale steps, so changing the scale re-tunes everything.
- **Piano roll**: rows are the steps of the song's scale (Pelog shows gamelan numbers 1 to 7, drums show
  their sounds). Click to add, drag to move, drag the edge to resize, double-click to delete. Snap and
  quantize. Shift-drag draws a selection box, Shift-click adds a note to it; then Delete, Ctrl/Cmd+C/X/V
  (paste at the playhead), Ctrl/Cmd+D (duplicate after), Ctrl/Cmd+A, arrows to transpose or move
  (Shift = octave / bar). A velocity lane under the grid sets how hard each note is played.
- **Draw Music**: turn on Draw Music and draw a melody line with the mouse; it becomes notes in the
  song's scale, on the grid.
- **MIDI keyboards** play the selected instrument (plugged in any time). Notes map to the nearest step
  of the song's scale, so a normal keyboard plays Pelog or Slendro in tune; drums start at C1.
- **53 built-in instruments** with the same ids as the prototype: gamelan (Saron, Bonang, Gender,
  Kenong, Kempul, Gong Ageng), Kendang, Suling, Kacapi, Sasando, Sape', Angklung, Kolintang, Talempong,
  Jegog, Tifa, world instruments, found sounds, simple vocal voices, piano, synths and drums.
  Gamelan bars, kettles and gongs, kendang skins, bamboo flutes and plucked strings are physical
  models: a mallet strike excites tuned modes (harder = brighter), gongs bloom and bend in pitch,
  ombak beats around the true pitch, and a player's hand damps the bar on release. Pitch accuracy
  is tested to within 3 cents in Pelog and Slendro.
- **Text-to-singing**: give a melody to a vocal instrument (Pop Vocal, Sinden, Dangdut Vocal, Mawwal,
  Choir, Dalang Suluk), right-click the track > Lyrics... and type the words. They are split into
  syllables and sung in the language chosen in the dialog (Bahasa Indonesia, Javanese, Sundanese,
  Malay, Tagalog, Spanish, Italian, Japanese romaji, and basic English: the words are respelled the
  way they sound and the language is kept with the track) on the notes: vowels, consonants, nasals and a rolled r from a formant voice. Each style sings its own way:
  pop scoops and light vibrato, Sinden glides (luk) and turns to the next scale step (gregel), Dangdut
  cengkok, all in the song's tuning. A - holds a vowel over the next note.
- **Speak Text** (File > Speak Text): text-to-speech in the same languages with a Woman, Man, Child
  or Elder voice, speed, pitch and expression (0 = robot monotone). Sentences fall at the end,
  questions rise, commas pause and stressed syllables lift. The speech lands as a clip at the
  playhead on a new track, ready for effects, Vocal Fix or the pitch editor. It is a formant voice
  made from rules (clear but synthetic); English uses a small dictionary plus spelling rules.
  **Natural voices** (Windows, macOS, Linux): Get Natural Voices downloads ten neural voices once (129 MB);
  they then speak 31 languages, Bahasa Indonesia included, on your computer without the internet. Listen
  plays the speech before you add it. See docs/natural-voices.md.
- **Vocal Fix**: right-click a recorded vocal clip > Vocal Fix. It corrects pitch to the song's own
  scale (Pelog, Slendro, Maqam, Raga... not only 12-TET). Natural keeps vibrato and ornaments such as
  luk, gregel and cengkok; Hard Tune gives the robotic effect. The original take comes back with Undo.
  **Add Harmony** (scale steps above or below, ornaments kept) and **Double** make new tracks under the
  vocal. Pitch shifting keeps the timing and the voice's formants.
- **Takes and comping**: press Rec again over a vocal clip and the new pass becomes a take of that
  clip (in a loop, every pass round the loop is a take). Double-click the clip (or right-click >
  Takes and Comping...) to see every take as a lane: drag across a take to use it there, or click a
  part of a take to use it for that part. Joins get a short crossfade. **Best Takes** comps
  automatically: it cuts in the pauses all takes share and picks, phrase by phrase, the take that is
  in tune with the song's scale, complete and not clipped.
- **Pitch Editor**: right-click a vocal clip > Pitch Editor (double-click a clip without takes). The
  sung line appears as notes over the song's scale steps. Drag a note to move it (it snaps to the
  scale, Alt = free), double-click to flatten its pitch drift, set its vibrato (none to double) and
  level. Timing mode moves a note earlier or later (drag it sideways) and makes it longer or shorter
  (drag its right edge); the gaps between the notes give or take the time. Align to Guide lines the
  notes (selected, or all) up with another vocal track that plays under the clip, such as the lead
  for a double or a reference take. Formant and Voice pitch
  change the whole clip's voice, with presets for a lower (male) or higher (female) voice, Child,
  Giant, Darker and Brighter. Edits are kept with the clip and can be changed again later from the
  original take.
- **Clean Up**: right-click a vocal clip > Clean Up. Noise Reduction (learns the hiss or room from
  the quiet moments), De-esser, Breath Reduction, Plosive Removal, Mouth Click Removal, or Clean Up
  Vocal for all of them in one go. Each tells you what it found; Undo brings the take back.
- **Synth engines**: Analog (subtractive, unison, resonant filter with its own envelope), FM (two
  operators, feedback, a second modulator), Wavetable (band-limited Classic, Vocal and Digital tables
  moved by an envelope and an LFO), Additive (drawbars, fading harmonics) and Granular. 14 presets in
  + Instrument > Synths. Every synth plays in the song's tuning.
- **Capture Anything**: record any object (a glass, a pot, a stone) on an audio track, right-click the
  clip > Capture Anything. OHMPACKS cuts the hits apart, trims the silence, detects each pitch, makes
  louder and softer hits into velocity layers and repeats into round robins, and adds a playable
  instrument track. Also from a file: + Instrument > Capture Anything from a Recording.
- **Ensemble player**: right-click a track's name > Generate Ensemble Part from this Melody. From a
  balungan it writes the parts around it as new tracks you can edit: Peking, Bonang (pipilan), Imbal
  (two sarons interlocking), Kotekan (Balinese polos and sangsih) and Colotomy (kenong, kempul, gong
  in a lancaran cycle). One undo removes them.
- **Tunings**: Pelog and Slendro of Surakarta and Yogyakarta, Degung (Sunda), Selisir (Bali), Maqam,
  Makam Rast in 53 commas, Raga, Japanese scales. Import any Scala `.scl` file; the tuning is saved in
  the song (non-octave scales work too).
- **Recorded instruments** (File > Sound Packs...): piano, upright piano, harmonium, a full drum kit
  and percussion, acoustic, electric and nylon guitars, electric bass, an orchestra (strings, violin,
  cello, contrabass, horn, trumpet, trombone, tuba, flute, clarinet, recorder, sax, harp, timpani),
  kalimba, ocarina, bagpipe, xylophone, tubular bells, a Javanese gamelan recorded at Casa da Música
  (saron, demung, peking, bonang, gender, slenthem, gambang, kenong, kempul, gong, kendang, kethuk),
  erhu, guzheng, kora, bansuri, daegeum, steel drum, banjo, ukulele, harmonica, sitar, tabla, oud,
  qanun, ney, darbuka, baglama, gayageum, handpan, angklung, talempong, rebana, glass harp, singing bowl and six recorded
  speaker cabinets for the IR Cabinet. Real samples with velocity layers and round robin, from free libraries (credits in
  `sounds/CREDITS.md`). They come with the app; turn them off to hear the synthesized versions. See
  `docs/sound-packs.md`.
- **Samplers from your own sounds**: + Instrument > New Sampler from Audio Files. Notes and dynamics
  come from the file names ("Gong C3 ff.wav"), files on the same note alternate (round robin), and
  the samples are stored inside the `.ohm`.
- **Musical typing**: the computer keyboard plays the selected instrument in the song's scale
  (A S D F G H J K L, octave Z/X, velocity C/V). Rec records the notes into the track, after one bar
  of count-in clicks.
- **Audio recording**: Rec on an audio track records the microphone after a one-bar count-in, lined up
  for device latency.
  Import WAV/AIFF/FLAC/OGG onto audio tracks.
- **Mixer**: channel strips with fader, pan, mute, solo and meters, plus master.
- **Effects**: the Effects tab shows the selected track's effects as a row of pedals, in signal
  order. + Add Effect: Noise Gate, Compressor, EQ, Boost, Overdrive, Distortion, Fuzz, Wah, Amp,
  Cabinet, Chorus, Flanger, Phaser, Tremolo, Auto Pan, Delay and Reverb. The footswitch bypasses a
  pedal (without a click), right-click moves, resets or removes it, double-click a knob for its
  default. Turning a knob never cuts a delay or reverb tail. Delays can follow the tempo (1/4, 1/8
  dotted...). Presets load a whole chain: Clean Chorus, Crunch Rhythm, High Gain Lead, Modern Metal,
  Fuzz Solo, Funk Wah, Surf Spring, Bass Amp, Acoustic Through Amp, Ethnic Crunch, Vocal Chain,
  Ambient Wash. Every track also has a Reverb Send to one shared hall.
- **Mixing and mastering**: Limiter (look-ahead brickwall), Multiband Compressor, Transient Shaper,
  De-esser, Tilt EQ, Saturation (Tape, Tube, Transistor), Bitcrusher, Ring Mod, Stereo Width (with mono
  bass) and Utility; the Compressor has VCA, FET, Opto and Vari-Mu characters. Effects > Master puts a
  chain on the master bus and shows its loudness in LUFS (short-term and momentary). Presets: Vocal
  Polish, Drum Bus, Bass Glue, Wide Pad, Lo-Fi, and for the master Master Polish, Loud Master,
  Gentle Master.
- **Modulators**: LFOs (Sine, Triangle, Square, Saw, Random, Smooth Random; free or in time with the
  song, from 4 bars to 1/16) and envelope followers that listen to a track (sidechain ducking). Right-
  click any effect knob > Modulate with; the knob shows a coloured ring with the range and the live
  value. Up to 8 modulators per song.
- **MIDI learn**: right-click a knob > MIDI Learn, then move a knob or fader on your controller.
- **AI Compose** (toolbar): describe the song in English or Indonesian ("dangdut koplo 140 bpm sedih,
  suling lead", "gamelan pelog lancaran", "lofi chill in A minor") or set genre, mood, tempo, key,
  scale, length, energy, complexity and swing. It writes every part as its own track of notes, with the
  song's sections (Intro, Verse, Chorus...) on the ruler. 38 genres:
  - Pop and rock: Pop, Rock, Ballad, Metal (double kick, palm-muted twin guitars, breakdown, solo), Punk
    Rock, Alternative Rock, Shoegaze (fuzz and reverb wall), Math Rock (tapped arpeggios over odd
    groupings), Post-Rock (a long crescendo), Blues (12-bar shuffle), Country / Folk.
  - Grooves: Funk, Hip Hop (boom bap), Lo-fi Hip Hop, Trap (half time, hat rolls, 808), R&B / Soul, Jazz
    (swing ride, walking bass, ii-V-I comping), Bossa Nova, Reggae (one drop, skank, organ bubble).
  - Electronic: EDM, House, Techno, Drum and Bass, Synthwave, Ambient, Cinematic.
  - Indonesia: Dangdut Koplo, Gamelan Jawa (lancaran: balungan, peking, bonang, kenong/kempul/gong,
    kendang, suling), Campursari, Gamelan Bali (kotekan), Joged Bumbung, Degung, Jaipongan, Keroncong.
  - India and the Arab world: Indian Raga (drone, sitar, bansuri, tabla in teental: alap, jor, gat,
    jhala), Bollywood (keherwa), Bhangra (dhol chaal), Arabic Maqam (oud, qanun, ney, darbuka maqsum).
  Each genre has its own drum, bass, guitar and keys patterns, chord progressions, form and effect
  sounds. Session players
  (drummer, bassist, keys, guitar, hand percussion) follow the chords; repeated sections play the same
  tune. Lock a track (right-click its name) and composing again keeps it (Hybrid). Right-click a section
  to regenerate it, loop it or rename it; right-click a part's name for a new variation.
- **Assistant** (tab): type what you want in English or Indonesian, e.g. "make the chorus louder",
  "add a gong on every 4th bar", "ganti tangga nada ke pelog", "tempo 128 lalu bisukan drum",
  "transpose up 2", "add delay to the lead", "master untuk spotify". Each command is one undo step.
  Autocorrect on the selected track: Smart Quantize (partial strength, chords move together, notes
  already close stay put), Humanize, Find Wrong Notes (strong-beat notes a semitone from the chord,
  with the nearest chord tone as the fix), the chords of every bar, and reharmonization ideas for a
  section (the accompaniment moves with the new chord). Mix Assistant: renders each part on its own
  and suggests levels by role, low cuts, compression and EQ or pan moves where two parts cover each
  other. Master Assistant: Tilt EQ, Multiband Compressor and Limiter set for Spotify (-14 LUFS),
  Apple Music (-16), YouTube (-14), TikTok (-13), CD (-10) or Club (-8), with a true-peak ceiling,
  measured on the whole song. Suggestions are listed with tick boxes; Apply Checked is one undo step.
- **Touch** (tab): the selected track played with fingers or the mouse, in the song's tuning. Keys are
  scale-locked (slide for a glissando, lower on a key is louder) with a chord strip of the song's chords.
  Gamelan, bells and metallophones get bars that ring until a second finger damps them (or Damp All);
  an angklung rattles while a bar is held, and on a phone or tablet shaking the device plays the held
  bars (harder shakes, louder rattles); drums and hand drums (kendang, tabla, darbuka) get pads; guitars and plucked strings get the chord's
  strings to swipe across (down or up strums). Rec Notes writes what you play into the track while the
  song plays.
- **Live Loops** (tab): the song's sections are scenes. Tap a scene to loop it; while playing, the change
  waits for the next bar line. Tap a cell to switch a track off or on in that scene. Stop goes back to the
  whole song. The scenes are saved in the .ohm.
- **Phone layout**: windows narrower than 760 px (phones, split view on tablets) get the Sketch layout:
  transport, tempo and AI Compose on top, and the Touch, Loops, Mixer and Assistant tabs full height.
- **Rig View**: the same chain drawn as hardware: stompboxes on a pedalboard, the amp head with
  chicken-head knobs standing on its cabinet (grille cloth, speakers showing through), and glowing
  cables from the guitar input through the pedals into the amp; effects after the cabinet sit in the
  amp's effects loop. Drag a knob, click a footswitch, click the amp or cabinet badge to change model.
- **Cloud sync** (desktop): File > Sync Folder picks a folder your computer already syncs (iCloud
  Drive, Google Drive, Dropbox or OneDrive are found for you, or choose any folder). Save to Sync Folder
  and Open from Sync Folder use an OHMPACKS folder inside it, so your songs follow you to other
  computers. A song open on another device shows a warning when you open it, and a song another device
  saved since you opened it is never overwritten: your save goes to "Song (from <this computer>).ohm"
  next to it. Conflict copies the services make are marked in the list, and iCloud songs not yet
  downloaded are fetched when you open them. On iPhone, iPad and Android, open and share songs through
  the Files app or Google Drive as before.
- **Rack View**: the View button goes Pedals, Rig, Rack. The rack shows the chain as 19-inch studio
  units stacked in signal order: a power switch with a lamp (bypass), the name plate, small displays
  for switches (click to pick) and aluminium knobs with a value arc (drag up or down, Shift for fine,
  double-click for the default).
- **Amp Capture**: teach OHMPACKS your own amp (or pedal, or whole rig with cabinet and mic).
  + Add Effect > Capture an Amp...: Make Test Signal adds a 40-second test track; play it through
  the amp and record the amp onto another audio track (or use any dry guitar part recorded at the
  same time as the amp). Pick the dry and amp tracks and press Capture. A small neural network learns
  the amp in the background (Quick about 20 s, Good about 1 min, Best about 3 min) and lands as an
  Amp Capture effect (Input, Output, Mix) on the dry track. Captures are saved inside the .ohm; pick
  another capture from the effect's button or the rack's display.
- **IR Cabinet and Convolution Reverb**: low-latency convolution (64 samples). IR Cabinet has the six
  cabinets captured as impulse responses, or your own IR file (Load IR File...); Convolution Reverb has
  Small Room, Studio Room, Concert Hall, Cathedral, Plate, Open Pavilion, Temple Courtyard and Cave, or
  your own IR. Your IR files are saved inside the .ohm.
- **Tuner**: Effects > Tuner listens to the audio input and shows the note, a cents needle and the
  nearest step of the song's scale (so a kacapi can be tuned to Pelog or Slendro).
- **Amp rig**: Electric Guitar tracks start with a gate, amp, cabinet and room reverb. Amps: Clean
  Amp, Bright Clean Amp, Crunch Amp, Classic Rock Amp, High Gain Amp, Modern High Gain Amp, Bass Amp,
  Acoustic Amp (oversampled tube stages, tone stack, power amp sag, presence). Cabinets: 1x12 and 2x12
  Open Back, 4x12 Closed Back, Bass 4x10, Bass 1x15, Acoustic Body, with a Close, Edge or Room mic.
- **Undo/redo** for every edit (Ctrl/Cmd+Z, Ctrl/Cmd+Shift+Z). Tracks can be moved up and down
  (track header menu).
- **Autosave**: unsaved work is copied every minute; after a crash, OHMPACKS offers to recover it.
- **Files**: save/open `.ohm` (zip with `project.json` and the recorded audio), open the web
  prototype's `*.ohm.json`.
- **Import**: File > Import MIDI (type 0/1; notes snapped to the song's scale, pitch bends read so a
  pelog part comes back on its own steps; tracks named like an OHMPACKS instrument get it back) and
  File > Import Audio as New Tracks (stems from GarageBand or any DAW, each on its own track at bar 1).
  Files can also be dropped on the window, and `.ohm` songs open with a double-click once installed.
- **Export** (File > Export...):
  - Song mixdown as WAV, AIFF, FLAC, OGG Vorbis or MP3; 16, 24 or 32-bit float; 44.1 to 192 kHz; TPDF
    dither; optional loudness target (Spotify -14, Apple Music -16, YouTube, TikTok, CD, Club) with
    the true peak kept under the ceiling.
  - Stems: one file per track, all from bar 1 and the same length, with or without track effects.
  - MIDI type 1 or 0: tempo, key, sections, track names, drums on channel 10 (General MIDI);
    microtonal one-voice parts (pelog, slendro, maqam) carry pitch bends.
  - Export for GarageBand: a folder with Stems/, MIDI/, Mix.wav and a README with the tempo, key and
    steps. (A native .band project is a closed format; this package is the reliable route.)
  - Kepatihan notation for gamelan songs: gatra of 4 beats, gong in ( ), kenong with ^.
  - Score: MusicXML for MuseScore, Sibelius, Dorico and Finale (key, tempo, sections, lyrics, ties;
    pelog and maqam steps keep their cents as a decimal alteration).
  - MP3 at 128, 192, 256 or 320 kbps (constant bit rate, 44.1 or 48 kHz, title tag and a LAME tag
    for the exact length and gapless playback), mixdown and stems. Encoded by LAME, which ships as a
    separate library beside the app on Windows, macOS and Linux (not yet on iPhone, iPad and Android).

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

MP3 export uses [LAME](https://lame.sourceforge.io) 3.100 (LGPL-2.0), unmodified, built from
`third_party/lame` as a separate shared library (`libmp3lame.dll` / `.dylib` / `.so`) that the app
loads at run time and that can be replaced. Its license and a notice ship in the app's `LAME` folder
(`third_party/lame/NOTICE.txt`).
