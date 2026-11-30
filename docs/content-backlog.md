# Content backlog

What ships today and what still needs to be recorded or modelled for the Phase 2 library.
Every library item keeps its original name with an English description, region, tuning and tags.

## What is playable now

| Category | Built in now | How it sounds |
|---|---|---|
| General: keys, guitars, bass, drums | Grand Piano, Electric Piano, Electric and Acoustic Guitar, Synth Bass, Drum Kit | Additive, string and drum models |
| Synths | Analog Lead, Analog Brass, Analog Strings, Analog Bass, FM Electric Piano, FM Bell, FM Bass, Wavetable Pad, Wavetable Lead, Wavetable Pluck, Drawbar Organ, Additive Keys, Granular Texture, Granular Voices | Synth engines (Phase 2c) |
| Indonesia | Saron, Saron Peking, Bonang, Gender, Kenong, Kempul, Gong Ageng, Kendang, Suling, Kacapi, Sasando, Sape', Angklung, Kolintang, Talempong, Jegog, Tifa | Physical models, tuned to the song's Pelog or Slendro |
| International ethnic | Koto, Guzheng, Oud, Qanun, Sitar, Kora, Shakuhachi, Ney, Bansuri, Darbuka, Tabla, Kalimba, Handpan | String, pipe and membrane models |
| Found sound | Water Drops, Glass Harp, Wind, Whisper, Stones, Bamboo Tubes, Plates and Cups, Singing Bowl | Modal and noise models |
| Your own sounds | Sampler from audio files, Capture Anything from a recording | Sampler with velocity layers and round robin |

Tunings: Pelog and Slendro (Surakarta, Yogyakarta), Degung, Selisir, Maqam, Makam Rast (53 commas),
Raga, Japanese In, Yo and Hirajoshi, and any Scala file.

## Still to do

### Engines
- Sampler: release triggers, legato and portamento, key switches for articulations, streaming
  from disk for large libraries, compressed lossless sample storage (FLAC inside packs).
- Pack format and downloader: base install small, packs on demand with checksums.
- Per-ensemble tuning: let a gamelan pack carry the measured tuning of its own set.
- Sample browser with waveform preview, key and tempo detection, "similar sounds" search.
- Loop library: tempo stretch to the song, transpose to the song's key and scale.

### Recording requirements (for every sampled pack)
- 48 kHz or 96 kHz, 24-bit WAV, mono close mic plus a stereo room pair where the instrument has a room sound.
- Every note of the instrument's real range (for gamelan: every key of the actual set, both Pelog and Slendro sets).
- Velocity layers: at least 3 (soft, medium, hard); 5 for keys and drums.
- Round robins: at least 3 per layer for anything struck or plucked.
- Release samples for keys, damped stops for metallophones (the player's hand), choked gongs.
- Articulations as separate takes: for strings (pizzicato, tremolo, slides), flutes (ornaments, overblown),
  kendang strokes by name (dhah, tak, tung, ket, dlang...).
- A reference tone and the tuner reading in cents for each key, saved in the pack metadata.
- Room noise below -60 dBFS; 2 seconds of silence after the longest ring.
- Metadata per file: instrument, original name, region, tuning, note (scale step and cents), layer, round robin, articulation, player, place, date, licence.

### Library items to add (by priority)

1. **Gamelan Jawa, complete**: Gong Suwukan, Ketuk, Kempyang, Bonang Panerus, Saron Demung,
   Slenthem, Gender Panerus, Gambang, Kendang Ageng, Ciblon and Ketipung, Bedhug, Rebab, Siter,
   Celempung. Sampled, both Pelog and Slendro sets.
2. **Bali**: Gangsa Pemade and Kantilan (paired ombak), Ugal, Jublag, Jegogan, Reyong, Trompong,
   Ceng-ceng, Kendang Bali, Gender Wayang, Rindik, Semar Pegulingan set, Suling Bali, Genggong.
3. **Sunda**: Kacapi Indung and Rincik, Tarawangsa, Jentreng, Calung, Kendang Sunda, Degung set
   (Jengglong, Goong), Karinding, Celempung Sunda.
4. **Sumatra, Kalimantan, Sulawesi, Nusa Tenggara, Maluku, Papua, Betawi**: every item listed in the
   master prompt, Phase 2 B (Saluang, Gordang Sambilan, Taganing, Sarune, Hasapi, Serunai, Rapa'i,
   Gambus, Gamolan, Panting, Gandrang, Pa'pompang, Gendang Beleq, Totobuang, Pikon and others).
5. **General instruments**: upright piano, organs (pipe), clavinet, harpsichord, celesta, accordion;
   nylon, 12-string, resonator, pedal steel, ukulele, banjo, mandolin; upright and fretless bass;
   jazz, funk and vintage kits, 808, 909 and drum machine kits; orchestral strings, brass, woodwinds,
   choir, harp, timpani; steel pan, marimba, vibraphone.
6. **International**: the rest of master prompt Phase 2 C (Shamisen, Taiko, Erhu, Pipa, Gayageum,
   Ranat, Dan Bau, Kulintang, Sarod, Santoor, Mridangam, Saz, Kemençe, Duduk, Morin Khuur,
   Nyckelharpa, Uilleann Pipes, Djembe, Balafon, Mbira, Charango, Berimbau, Didgeridoo,
   Hurdy-gurdy, Cimbalom and others).
7. **Found sound packs**: water, air, kitchen and glass (glasses tuned to scales), earth and stone,
   wood and plants, metal, body and voice (Kecak-style chant), animals and ambience (jangkrik,
   frogs, cicadas), urban, temple bells and bowls. Each with ensemble patterns.
8. **Loops**: 10,000+ royalty-free loops across the genres in the master prompt (Dangdut, Koplo,
   Keroncong, Campursari, Jaipongan, Pop Sunda, Kecak and the rest), tagged by genre, tempo, key,
   mood, instrument and region.
