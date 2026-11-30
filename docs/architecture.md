# OHMPACKS architecture (v1 draft)

## Layers

```
app (JUCE UI: tracks, editors, mixer, amp rig, AI panels)
  │  message bus: lock-free FIFOs UI → audio, atomics/snapshots audio → UI
engine (JUCE AudioProcessorGraph: tracks, buses, plugins, transport)
  │
core (no JUCE: tuning, DSP blocks, instruments, project model, .ohm I/O)
  │
ai (AI Service interface: on-device ONNX first, optional cloud)
```

## Threads

| Thread | Does | Never |
|---|---|---|
| Audio (real-time) | renders the graph, reads parameter atomics, pushes meter values | allocate, lock, log, touch files |
| Message (UI) | edits the project model through commands (undo stack), sends graph changes | block on audio |
| Worker pool | sample streaming, waveform peaks, AI inference, export renders | touch UI components |

Graph changes are built off the audio thread and swapped in atomically.

Phase 1 implementation: the UI edits `ohm::Project`, compiles it into an immutable `ohm::Song`
(`compileSong`) and publishes it with `SnapshotExchange`; the audio thread picks up the newest Song
at the start of each block and hands the old one back to the UI thread to delete. Live notes, seeks
and note-offs travel through an `SpscQueue`; recorded input goes back through a `SampleRing`.
Sequencing runs in 32-sample chunks (0.7 ms at 48 kHz).

## Project model

Notes are stored as scale steps plus a project-wide (later per-section) tuning map, so a song can
move from Major to Pelog in one click. Drum instruments use row indexes. Vocal notes carry a lyric
syllable. See `ohm-format.md`.

## Undo

Phase 1 uses snapshot undo (`ohm::History`, 200 steps): the project is copied before each edit.
A command pattern with named steps can replace it when projects get large. Autosave every 60 s and crash recovery from the last autosave.

## Plugins

Host VST3, AU (macOS) and CLAP. OHMPACKS's own instruments and effects also ship as plugins so they
work inside other DAWs, including GarageBand through AU.

## AI Service

One interface (`compose`, `continue`, `correctPitch`, `separateStems`, `singText`...) with two backends:
on-device (ONNX Runtime: CoreML, DirectML, NNAPI) and cloud. The UI never knows which one answered.
