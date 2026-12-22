# FH Talk Box

A talk box (VST3, Windows) by Faderhaus. A synth (MIDI) or an instrument on the sidechain plays through a speaker,
a plastic tube and the shape of your mouth: the plugin tracks the vocal formants of your voice (LPC, every ~4 ms) and
filters the carrier with them - the wet, "talking" sound that differs from a filter-bank vocoder.

[![ko-fi](https://ko-fi.com/img/githubbutton_sm.svg)](https://ko-fi.com/Z6C22C3YPM)

- **Carrier:** Synth (Saw, Square, Pulse, Brass; mono with glide or poly; octave) or Sidechain (guitar, keys).
- **Mouth:** resonance (formant sharpness), vowel (pushes vowel peaks over the valleys), tube (hollow resonances,
  darker), consonants (mic bleed of S/T/K).
- **Output:** drive (overdriven talk box driver), mix, output.
- **Display:** stage with driver, tube and a mouth that opens with the detected formants, vowel letter and mouth curve.
- **Presets:** Funk Talk Box, 80s Poly, Smooth R&B, Bass Mouth, Guitar Talk Box, Keys Talk Box.
- No latency. English by default, German in Faderhaus; light and dark; scalable window.

## Routing in FL Studio

Put the plugin on the vocal mixer track. To play the internal synth, add a **MIDI Out** channel in the Channel Rack,
set its port to the one shown in the plugin's wrapper (Settings → MIDI input port) and write notes in its piano roll.
For the sidechain: route the instrument's mixer track to the vocal track with **Sidechain to this track**, then pick
it as input 2 in the wrapper's Processing tab (or in the plugin's sidechain input).

## Build

```
cmake -S . -B build -A x64
cmake --build build --config Release
build\PbTalkBoxTest_artefacts\Release\PbTalkBoxTest.exe
```

`kit/` and `design/` are copies of the shared plugin kit and design system.
