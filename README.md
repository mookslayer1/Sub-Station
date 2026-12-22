# Sub Station

**SJAM Audio: a two-band bass strip.**

Sub Station puts a classic desk trick into one plug-in: bring the bass DI up on two channels, split them at about 120 Hz, and work on the sub and the audible mid-range separately, then put them back together through a final EQ.

![Sub Station](docs/screenshot.png)

## Signal flow

```
Input
  └─ Full band: Sub HPF → Mid LPF → 2 tight NOTES (snap-to-pitch, optional dynamic, optional harmonics)
  └─ Crossover (24 dB/oct Linkwitz-Riley, 60–250 Hz)
       ├─ SUB:  LPF                 → COMP (Opto/FET) → DRIVE (Sat/Clip) → Level, Ø, Solo, Mute
       └─ MID:  HPF → 2 OVERTONE bells → COMP (Opto/FET) → DRIVE (Sat/Clip) → Level, Ø, Solo, Mute
  └─ Sum → 4-band MASTER EQ (bands 1 & 4 switchable to shelves) → Output
```

The notes, the sub HPF and the mid LPF sit in front of the crossover. A note near the crossover therefore
gets cut as a whole note, not just the half of it that lands in the sub band. Because the HPF and LPF act on
both bands equally, the bands still sum flat.

## The graph

The graph shows the whole strip at a glance:

- **Live spectrum:** the output is filled, amber below the crossover and teal above it. The input is shown as a faint line behind it.
- **The actual EQ curve:** the white line is the strip's total response, and the dashed lines show the sub and mid paths. Tests check it against the audio engine to within 0.1 dB in both engines.
- **Drag any handle:** N1/N2 are the notes, B1/B2 the overtone bells and 1–4 the master EQ. The triangles are the HPF/LPF filters, and the X tab at the top moves the crossover.
  - The **mouse wheel** changes Q.
  - **Shift-drag** changes gain only.
  - **Double-click** resets the gain.
  - **Hover** for a readout.
- **Dynamic notes:** a dynamic note's handle moves live as it acts, with a ghost marking where it's set.
- **Peak note:** a tuner-style readout of the strongest bass fundamental, showing note name, Hz and cents.
- **Open-string markers:** B0, E1, A1, D2 and G2 are marked along the top.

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

**Filters:** HPF and LPF on each band, with a stepped dB/OCT knob: 6, 12, 18, 24, 48 or 72 dB/oct (Butterworth; 24 is the default, and sessions from v1.4 or earlier keep their 12 or 24). The sub HPF (15–150 Hz, on by default at 30 Hz) handles rumble. The mid LPF (1–20 kHz, on by default at 8 kHz) tames string and fret noise.

**Notes (sub):** two very narrow bells (Q 1–30, −24/+12 dB) for single notes that jump out or vanish. The frequency readout shows the note name (e.g. `41.2 Hz E1`).
- **SNAP** locks both notes to the nearest equal-tempered pitch (A = 440 Hz).
- **HARM** applies the same move to each note's 2nd and 3rd harmonics, at 70% and 50% depth. The fundamental of a low E is mostly felt rather than heard; its harmonics are the part you actually hear on headphones and small speakers.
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
  Graph.*                      Spectrum, EQ curve, draggable handles, peak-note readout
Tests/TestMain.cpp             Offline test runner
```

LA-2A and 1176 are trademarks of their respective owners. They're mentioned only to describe the style of compression being modelled.

## Keyboard control

Click any knob or slider, then use **Up / Down** to nudge it: 1% of its travel per press, **Shift** for fine (0.1%), **Cmd** for coarse (10%). Hold the key to keep it moving, and press **Esc** to let go. A run of presses records as one automation move. The graph works the same way: click a node, then Up / Down moves its gain (or its frequency, for nodes without gain).
