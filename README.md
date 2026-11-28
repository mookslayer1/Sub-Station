# Sub Station

**SJAM Audio: a two-band bass strip.**

Sub Station puts a classic desk trick into one plug-in: bring the bass DI up on two channels, split them at about 120 Hz, and work on the sub and the audible mid-range separately, then put them back together through a final EQ.

![Sub Station](docs/screenshot.png)

## Signal flow

```
Input
  └─ Crossover (24 dB/oct Linkwitz-Riley, 60–250 Hz)
       ├─ SUB:  HPF / LPF → 2 tight NOTES (snap-to-pitch, optional dynamic) → COMP (Opto/FET) → DRIVE (Sat/Clip) → Level, Ø, Solo, Mute
       └─ MID:  HPF / LPF → 2 OVERTONE bells                                  → COMP (Opto/FET) → DRIVE (Sat/Clip) → Level, Ø, Solo, Mute
  └─ Sum → 4-band MASTER EQ (bands 1 & 4 switchable to shelves) → Output
```

## The ON AIR lamp

The lamp is a mode switch for the whole engine. The controls and the sound stay the same; only the processing underneath changes.

| | ON AIR (lit) | Off |
|---|---|---|
| Use it for | Live desks, tracking, monitoring | Mixing / bouncing |
| Crossover | Minimum-phase LR4 IIR | **Linear-phase** FIR with the exact LR4 magnitude, so there's no phase shift around the crossover |
| Drive oversampling | 2× polyphase IIR | 8× linear-phase FIR |
| Latency @ 48 kHz | ~3 samples (0.1 ms) | ~2100 samples (~44 ms, reported to the host for delay compensation) |

The current latency is shown under the lamp. Switching modes clears the processing and fades back in over 30 ms, so it doesn't thump.

## Sections

**Filters:** HPF and LPF on each band, 12 or 24 dB/oct. The sub HPF (15–150 Hz, on by default at 30 Hz) handles rumble. The mid LPF (1–20 kHz, on by default at 8 kHz) tames string and fret noise.

**Notes (sub):** two very narrow bells (Q 1–30, −24/+12 dB) for single notes that jump out or vanish. The frequency readout shows the note name (e.g. `41.2 Hz E1`).
- **SNAP** locks both notes to the nearest equal-tempered pitch (A = 440 Hz).
- **DYN** makes a note dynamic: the cut only happens when that note rings above **THRESH**, and the full cut is reached 6 dB over. The live gain is shown under the button.

**Overtones (mid):** two musical bells (150 Hz–6 kHz, ±15 dB, Q 0.3–5).

**Comp:** each band can be switched between two styles.
- **OPTO** (LA-2A style): Peak Reduction, Gain and Limit. Fixed ~10 ms attack. The release is two-stage and depends on the programme: about 60 ms for the first half, then 0.5–3 s depending on how hard the cell has been working.
- **FET** (1176 style): Input, Output, Attack, Release and Ratio 4/8/12/20/ALL. As on the hardware, 7 is fastest (attack 800 µs → 20 µs, release 1.1 s → 50 ms). **ALL** is "all buttons in": harder ratio, gain-reduction overshoot and some grit. The Input knob is level-compensated, so turning it up adds compression rather than volume.
- **MIX** gives parallel compression. The GR meter sits on the right.

**Drive:** **SAT** (asymmetric tanh: warm, 2nd and 3rd harmonics) or **CLIP** (linear up to a knee, then a rounded ceiling). Drive is always oversampled and has auto gain, matched at −12 dBFS, so turning it up changes the character rather than the level. Mix gives parallel drive.

**Master EQ:** four overlapping bells across both bands. Band 1 can switch to a low shelf and band 4 to a high shelf.

The editor can be resized from the corner.

## Building

The build needs CMake 3.22+ and a C++17 compiler. JUCE 8.0.4 is downloaded automatically, or you can point `-DSJAM_JUCE_PATH` at a local copy.

```bash
cmake -B build -DCMAKE_BUILD_TYPE=Release
cmake --build build --config Release --parallel
```

On every push, GitHub Actions builds a universal (Apple Silicon + Intel) VST3 and AU, runs the DSP tests, and uploads a `.dmg` installer as a build artifact.

### Tests

```bash
cmake -B build -DCMAKE_BUILD_TYPE=Release -DSJAM_BUILD_TESTS=ON
cmake --build build --parallel
./build/SubStationTests_artefacts/Release/SubStationTests
```

The tests run in both engines. They check that:
- the crossover sums flat
- the reported latency matches the real latency
- both compressors work, including all-buttons mode
- dynamic notes only cut loud notes
- note snap works
- drive stays level-matched
- mute, master EQ, switching ON AIR mid-stream, and state save/restore all work

The test run also renders the editor to `editor.png`.

## Layout

```
Source/
  DSP/Biquad.h                 RBJ biquads, HPF/LPF, DC blocker, note snap/name helpers
  DSP/Dynamics.h               Opto + FET compressors, dynamic bell, saturation curves
  DSP/LinearPhaseCrossover.h   Studio-mode FIR kernel design
  Parameters.*                 All parameters
  PluginProcessor.*            Engine
  PluginEditor.*               UI, including the ON AIR lamp
Tests/TestMain.cpp             Offline test runner
```

LA-2A and 1176 are trademarks of their respective owners. They're mentioned only to describe the style of compression being modelled.
