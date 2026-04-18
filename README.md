# SNES Synth

An Audio Unit plugin project aimed at emulating the Super Nintendo's S-DSP audio chip. The current codebase ships a small MIDI-playable prototype so the plugin is usable while the SNES-accurate DSP path is still being built out.

## Current Status

Implemented today:

- **8-voice MIDI prototype** using a lightweight internal voice engine
- **Realtime-safe audio rendering** with no allocations in `processBlock`
- **Persisted output level** stored through `AudioProcessorValueTreeState`
- **AU, VST3, CLAP, and standalone builds** through JUCE + Pamplejuce

Planned SNES-accurate work:

- **BRR decoding** for native SNES sample playback
- **Gaussian interpolation** matching the hardware coefficient table
- **Hardware-style ADSR and gain envelopes**
- **Echo / FIR reverb** with SNES-style delay and feedback behavior
- **32 kHz internal DSP clock** with host-rate resampling

## Requirements

- macOS (Apple Silicon or Intel)
- Xcode 14+
- CMake 3.25+
- Logic Pro, GarageBand, or any AU-compatible DAW

## Building

```bash
# Clone with submodules (JUCE, melatonin_inspector, clap-juce-extensions)
git clone --recurse-submodules https://github.com/YOUR_USERNAME/snes-synth.git
cd snes-synth

# Configure
cmake -B build -G Xcode

# Build the AU plugin
cmake --build build --config Debug --target SnesSynth_AU
```

The plugin is automatically copied to `~/Library/Audio/Plug-Ins/Components/` after each build.

## Plugin Formats

| Format | Status |
|--------|--------|
| AU (Audio Units) | ✅ Logic Pro, GarageBand |
| VST3 | ✅ Ableton, Reaper, Cubase |
| CLAP | ✅ Bitwig, Reaper |
| Standalone | ✅ |

## Running Tests

Build the unit-test target first, then run `ctest`:

```bash
cmake --build build --config Debug --target Tests
ctest --test-dir build --verbose --output-on-failure -C Debug
```

Benchmarks are built separately and are not part of the default `ctest` run:

```bash
cmake --build build --config Debug --target Benchmarks
./build/Debug/Benchmarks
```

## Validating the AU Plugin

```bash
auval -v aumu Sn01 Snes
```

## Architecture

Built on [JUCE 8](https://juce.com) via the [Pamplejuce](https://github.com/sudara/pamplejuce) template. The current processor uses a simple internal synth voice as a functional placeholder while the SNES-specific BRR, interpolation, envelope, and echo stages are implemented.

## License

[MIT](LICENSE)
