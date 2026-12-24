# Natural voices (Speak Text)

The natural voices are **Supertonic 3** (Supertone Inc.), a 99M-parameter text-to-speech model that runs on
the computer with ONNX Runtime. Ten voices (five women, five men), 44.1 kHz, 31 languages including Bahasa
Indonesia. Nothing is sent anywhere: after one download it works offline.

| Part | Where | License |
|---|---|---|
| Model code this follows | [supertonic](https://github.com/supertone-oss-archive/supertonic) | MIT |
| Model weights (8-bit, `sherpa-onnx-supertonic-3-tts-int8-2026-05-11.tar.bz2`, 129 MB) | downloaded by the app from the [sherpa-onnx](https://github.com/k2-fsa/sherpa-onnx) release `tts-models`, pinned by SHA-256 | OpenRAIL-M: commercial use allowed, with use restrictions the app shows before the download |
| ONNX Runtime 1.32.0 | linked statically (`cmake/OnnxRuntime.cmake`) | MIT, notices in `sounds/licenses/` |
| libbzip2 1.0.8 | `third_party/bzip2`, unpacks the download | BSD-style |

Installed in the person's application data folder, `OHMPACKS/Voices/supertonic-3` (`OHM_VOICES` overrides it).
Speak Text > Remove Natural Voices deletes it.

## How it works

1. `core/src/NaturalText.cpp` cleans the text, writes numbers out in words for Indonesian, Javanese,
   Sundanese and Malay (the model misreads long ones), packs sentences into chunks and decomposes characters
   (NFKD, table from `tools/voices/make_nfkd_table.py`).
2. `app/Source/NaturalVoices.cpp` runs four networks: duration, text encoder, eight denoising steps, vocoder.
   The noise is seeded from the text, so the same settings give the same take.
3. Pitch uses the pitch editor's voice transform (`transformVoice`). Speed is given to the model.

Javanese, Sundanese and Malay are read with the Indonesian pronunciation and Tagalog without a language tag,
because the model was not trained on them.

## Platforms

Windows x64, macOS (Apple silicon and Intel) and Linux x86_64. iPhone, iPad and Android build without it and
offer the built-in formant voice. `-DOHM_NATURAL_VOICES=OFF` leaves it out on the desktop too.

CI runs the self-test with `OHM_TEST_VOICES=1`: it downloads the voices with the app's own code, installs them
and checks speech in Indonesian, English and Japanese on each desktop system.
