# SQRT error: glitch machine

## Download

Ready-to-install zips (macOS universal Intel + Apple Silicon, Windows 64-bit) are on this repository's
**Releases** page. Every push to `main` rebuilds everything (**Actions** tab); to publish a new version, create a
release on GitHub (**Releases > Draft a new release**, new tag `vX.Y.Z`) and the zips are built and attached to it
automatically. Alternatively: **Actions > Build > Run workflow** and type the new tag in *release_tag*.
Installation steps are in the README file inside the zip.

JUCE audio effect (AU, VST3, Standalone) with MIDI input. Nine lanes in series: one generates pure signals, eight
break the sound. You play them with a sequencer synced to the DAW, with random errors or by hand. With no errors
active the audio passes through identical, sample for sample. Dependency-free C++17 DSP engine (`src/`).

![editor](demo/editor.png)

## Building

```
cmake -B build -DCMAKE_BUILD_TYPE=Release
cmake --build build --config Release -j4 --target SqrtError_AU SqrtError_VST3 SqrtError_Standalone engine_test
```

JUCE 8.0.4 is downloaded on the first configure (or pass `-DJUCE_DIR=/path/to/JUCE` to reuse a local checkout).
On Windows drop the `_AU` target; for a universal Mac build add `-DCMAKE_OSX_ARCHITECTURES="arm64;x86_64"`.
The build copies the plugins into the system plug-in folders (`-DSQER_COPY_PLUGIN=OFF` disables that).
AU: type "music effect", `aumf Sqer Stpl`. Engine test: `engine_test`.

## Patterns

- **Click** a cell to switch it on or off. **Drag vertically** = height, **to the right** = a longer error.
  **Right-click** (or alt) = joins the cell to the previous one or splits it. Joined cells are a single error, split cells restart.
- The **square** on the left holds the error while you press it. The **name** switches the lane on and off.
- **A-H**: 8 patterns. **MUTATE** changes a few cells and a few knobs, **RANDOM** writes a new pattern,
  **UNDO** goes back (pressed twice it redoes).
- **MIDI**: notes 36-44 (C1-G#1 in Live) = Signal, Shuffle, Repeat, Spin, Skip, Hang, Scratch, Codec, Data, with velocity as height.
  Notes 48-55 = patterns A-H.
- The disc on the right spins slowly, shakes with Skip and stops with Hang. Its name gets selected when there is an error.
- The waveform below is the output, aligned to the steps: filled where there is an error, outline only where the sound is clean.

## The errors, in the order the signal goes through them

| Error | What it does | Cell height |
|---|---|---|
| **Signal** | pure signals instead of the input: one-sample clicks, sines, noise, pulse trains, the input's bits read as audio, or a mix. RATE repeats them inside a long cell, jumping between left and right; LENGTH Hold = until the end of the cell | pitch, four octaves (Click and Mixed: click volume) |
| **Shuffle** | slices of the last beats in the wrong order, also backwards or at half/double speed | how many slices are replaced |
| **Repeat** | the buffer restarts: ACCEL shortens every loop, PITCH transposes it, DECAY fades it out | size: whole, 1/2, 1/4, 1/8 |
| **Spin** | the motor stops, restarts, goes backwards, runs at half speed or spins unevenly | how much |
| **Skip** | the laser loses the track and jumps back one or more turns of the disc | how long it stays stuck |
| **Hang** | the audio driver freezes on a buffer of 64 to 8192 samples | pitch, two octaves in semitones |
| **Scratch** | scratches and dirt through the error correction of a real CD | damage |
| **Codec** | MDCT codec without enough bits, lost frames and corrupted frames | damage |
| **Data** | crush, flipped bits, overflow, swapped bytes, mu-law read as linear, XOR | how audible |

**CHANCE** is the probability that a step actually happens.

## Sequence, Player, Generations, Output

- **ERRORS**: random errors in the empty steps. Works without a pattern too, and never touches Signal. **LOCK** repeats
  the same choices every 1-8 loops, **SEED** picks different ones. **CHAIN** plays 2, 4 or 8 patterns in a row.
- **RADIUS**: where the laser reads. One turn lasts 126 ms at the centre and 291 ms at the edge, as on a CD at 1.25 m/s:
  it is the length of the jumps and the rhythm of the scratches. **TURN** locks the turn to the song tempo.
- **CLICK**: crossfade on every jump. 0 = dry clicks, high values = soft, for pads.
- **Generations**: the output is "remastered" onto the next disc with its errors, after LENGTH. Turned up it becomes a
  rotting drone.
- **LISTEN Errors**: silence whenever there is no error. With Signal only signals and silence remain, even on an empty
  track with the DAW playing. With Generations it makes clouds of errors only.

## How faithful the CD is

Modelled: 6-sample stereo frames, 28 symbols spread over 109 frames, even and odd samples separated, C2 repairing up to
4 flagged symbols. Measured in the tests: scratches fully repaired up to 2.6 mm, lost samples always isolated (hence
interpolatable) up to 8.2 mm, holes beyond that. Simplified: C1 flags broken frames without doing the Reed-Solomon
maths, and a scratch always breaks whole frames.
The codec is an MDCT with masking and bit allocation, not a real MP3 decoder.

## Technical

- Latency 1088 samples at 44.1/48 kHz (about 23 ms), reported to the DAW: the codec and the interpolation need it.
  Playing live you hear it.
- CPU measured on Linux: about 0.4% of a core when idle, 1.6% with all 9 lanes together.
- The sequencer is a pure function of the step number: the same bounce always sounds the same and does not depend on
  the buffer size.
- `src/signals.*` generators, `src/heads.*` reads from the past (Shuffle, Repeat, Spin, Skip, Hang), `src/cd_errors.*`,
  `src/codec.*`, `src/data_errors.*`, `src/sequencer.*`, `src/engine.*`. `plugin/Presets.cpp`: 34 presets.
- `test/PluginCheck.cpp` and `test/RenderDemo.cpp` are built with `-DSQER_BUILD_PLUGIN_CHECK=ON`.
