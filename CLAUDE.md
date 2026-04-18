# CLAUDE.md

This file provides guidance to Claude Code (claude.ai/code) when working with code in this repository.

## About This Project

SNES Synth is an Audio Unit (AU) plugin for Logic Pro that emulates the Super Nintendo's S-DSP audio chip. It is built on the [Pamplejuce](https://github.com/sudara/pamplejuce) JUCE template using CMake, C++23, Catch2 tests, and melatonin_inspector.

MIDI input triggers SNES DSP voices that decode BRR (Bit Rate Reduction) samples with hardware-accurate Gaussian interpolation, exponential ADSR envelopes, and an 8-tap FIR echo/reverb — all running internally at 32 kHz and resampled to the host rate.

Plugin IDs: Manufacturer `Snes`, Code `Sn01`. Bundle ID: `com.snes-synth.snes-synth`.

## Build Commands

```bash
# Configure (Xcode generator — run once, or after CMakeLists.txt changes)
cmake -B build -G Xcode

# Build AU plugin (primary target for Logic Pro development)
cmake --build build --config Debug --target SnesSynth_AU

# Build all formats
cmake --build build --config Debug

# Run all tests
ctest --test-dir build --verbose --output-on-failure -C Debug

# Run a single test by name (Catch2 tag or substring)
./build/Debug/Tests "[gaussian]"
./build/Debug/Tests "SnesVoice produces non-zero"

# Validate AU plugin (aumu = Music Device / instrument type)
auval -v aumu Sn01 Snes

# Force Logic Pro to rescan plugins if it doesn't pick up a new build
killall -9 coreaudiod
```

The AU plugin auto-copies to `~/Library/Audio/Plug-Ins/Components/` after each build (`COPY_PLUGIN_AFTER_BUILD TRUE` in CMakeLists.txt).

## SNES DSP Architecture (what we're building)

The S-DSP processes 8 independent voices. Each voice runs this pipeline per sample tick:

```
BRR Decode → Gaussian Interpolation → ADSR Envelope → Stereo Volume → [Sum 8 voices] → Echo FIR → DAC
```

**BRR (Bit Rate Reduction)**: SNES ADPCM format. 9 bytes encodes 16 samples. Each block has a header byte `[RANGE:4][FILTER:2][LOOP:1][END:1]` and 4 prediction filters. Hardware-accurate integer arithmetic is required.

**Gaussian Interpolation**: Mandatory for authenticity — games were mixed assuming it. A 512-entry coefficient table blends 4 consecutive decoded samples. Source the exact table from Snes9x. Bypassing it makes samples sound too bright.

**Pitch Counter**: 14-bit 2.12 fixed-point. `$1000` = native 32 kHz playback. MIDI note → pitch: `pitchReg = (noteHz / sampleRootHz) * 0x1000`.

**ADSR Envelope**: 11-bit internal value (0–2047). Do NOT use JUCE's built-in ADSR (linear curves). Implement the SNES 32-entry period table and exponential decay: `env -= 1; env -= env >> 8`.

**Echo/FIR**: Ring buffer with 8-tap FIR filter (8-bit signed 1.7 fixed-point). Absolute sum of FIR taps must stay ≤ 128. Positive EFB = warm reverb; negative EFB = metallic ring.

**Sample rate**: DSP runs internally at 32,000 Hz. Resample output to host rate (44.1/48 kHz).

## Source Map

| File | Role |
|---|---|
| `SnesVoiceState.h/.cpp` | Pure SNES DSP state (no JUCE): BRR decoder fields, Gaussian offset, ADSR registers, ENVCNT table |
| `SnesVoice.h/.cpp` | JUCE `SynthesiserVoice`: drives `SnesVoiceState`, does 32 kHz render + Lagrange resampling to host rate |
| `SnesSound.h` | JUCE `SynthesiserSound`: wraps BRR data; indexed vs. unindexed selection for built-in vs. SPC-loaded sounds |
| `SnesGaussian.h` | 512-entry Gaussian coefficient table (exact Snes9x values) |
| `SnesEchoProcessor.h` | 8-tap FIR echo/reverb; runs at host rate after voice mix |
| `SpcLoader.h/.cpp` | Parses raw `.spc` file bytes and extracts BRR samples + ADSR from the DSP register snapshot |
| `PluginProcessor.h/.cpp` | Owns `juce::Synthesiser` (8 `SnesVoice`s), `SnesEchoProcessor`, APVTS, SPC loading |
| `PluginEditor.h/.cpp` | SNES-themed UI: voice meters, ADSR controls, echo controls, SPC load button, virtual keyboard |
| `AdsrCurveComponent.h` | Draws live ADSR envelope curve; reads APVTS parameters directly |
| `AdsrPresetComponent.h` | Preset strip (e.g. "Ambient", "Pluck") that writes ADSR params into APVTS |
| `VoiceMeterComponent.h` | 8-voice activity meters; reads `envelopeLevel_` atomics on timer callback |

**SharedCode**: All source in `source/` compiles into an `INTERFACE` library that links to both the plugin target and the Tests target — this avoids ODR violations when the same code is tested.

**Assets**: `assets/snes_ep.brr` and `assets/snes_organ.brr` are the two built-in sounds. Any file placed in `assets/` is automatically embedded via `juce_add_binary_data` and accessible as `BinaryData::name` and `BinaryData::nameSize`.

**APVTS parameter IDs**: `"ar"`, `"dr"`, `"sl"`, `"sr"` (ADSR, integer 0–15/7/7/31), `"echoMix"`, `"echoDelay"`, `"echoFeedback"`, `"sampleSelect"` (combo box).

**SPC loading**: `PluginProcessor::loadFromSpc()` calls `SpcLoader::parse()`, populates `spcSamples_`, and replaces all synth sounds with `SnesSound` objects built from each extracted `SpcSample`. Call from the message thread only. After loading, `setSpcSampleIndex(i)` switches the active sample.

**Debug UI**: In Debug builds, an "Inspect" button in the editor opens `melatonin::Inspector` for component tree inspection.

## Realtime Safety

All code in `processBlock` runs on the audio thread:
- Pre-allocate everything in `prepareToPlay()` — no `new`/`delete`, no `push_back`, no string building
- Use `std::array` or pre-sized buffers, not `std::vector` with dynamic growth
- Use `juce::AbstractFifo` for lock-free inter-thread communication
- `juce::ScopedNoDenormals` at the top of `processBlock` is essential — echo feedback generates denormals

## Code Style

`.clang-format` configured: Allman-style braces, 4-space indentation, no column limit.

Clangd/LSP will report false-positive errors for JUCE macro-generated symbols (e.g. `JucePlugin_Name`, `BinaryData::*`). Ignore these — if the CMake build passes, the code is correct.
