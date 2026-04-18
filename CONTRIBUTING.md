# Contributing to SNES Synth

## Getting Started

```bash
git clone --recurse-submodules https://github.com/YOUR_USERNAME/snes-synth.git
cd snes-synth
cmake -B build -G Xcode
cmake --build build --config Debug --target SnesSynth_AU
```

Run tests before submitting anything:

```bash
ctest --test-dir build --verbose --output-on-failure -C Debug
```

## Hardware Accuracy

This plugin emulates the SNES S-DSP chip. **Accuracy is the primary goal** — any DSP implementation must match hardware behavior, not approximate it.

Before changing the BRR decoder, Gaussian interpolation, ADSR, or echo/FIR:

- Cross-reference against the [Fullsnes hardware reference](https://problemkaputt.de/fullsnes.htm) and the [SNESdev Wiki](https://snes.nesdev.org/wiki/S-DSP_registers)
- Validate against [Snes9x's S-DSP implementation](https://github.com/snes9xgit/snes9x/blob/master/spc/SDSP.cpp) — it is the authoritative reference
- The Gaussian coefficient table must be sourced from hardware measurements, not computed

If your change intentionally deviates from hardware (e.g. an extended mode or quality-of-life feature), document the deviation clearly in both code comments and the PR description.

## Realtime Safety

All code that executes in `processBlock` must be realtime-safe:

- No dynamic allocation (`new`, `delete`, `push_back`, `std::string` building)
- No blocking (`std::mutex::lock`, file I/O, `sleep`)
- Pre-allocate in `prepareToPlay`; use `std::array` or fixed-capacity buffers

## Code Style

Format with clang-format before committing:

```bash
find source tests -name "*.cpp" -o -name "*.h" | xargs clang-format -i
```

Allman-style braces, 4-space indentation. The `.clang-format` file is authoritative.

## Submitting Changes

1. Open an issue first for anything beyond a small bug fix — DSP behavior changes deserve discussion
2. One logical change per PR
3. All tests must pass; add tests for new DSP behavior
4. Validate the AU plugin: `auval -v aumu Sn01 Snes`
