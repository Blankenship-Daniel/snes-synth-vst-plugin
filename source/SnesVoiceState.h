// SnesVoiceState.h
// Per-voice SNES DSP decoder state. No JUCE dependency — plain C++ struct so
// it can be unit-tested without pulling in the full JUCE graph.
//
// Fixed-point formats used by the DSP:
//   pitchReg  — 14-bit 2.12: integer part (bits 13:12) = octave multiplier,
//               fractional part (bits 11:0) = sub-sample advance per tick.
//               0x1000 = play at native 32 kHz; 0x0800 = half speed (one octave down).
//   gaussOffset — upper 3 bits select which 4 of the 12 ring-buffer samples to
//               interpolate; lower bits are unused by the Gaussian table lookup.
//
// ADSR parameter ranges (matching SNES hardware register bit widths):
//   ar (Attack Rate)   : 0–15   (0 = slowest,  15 = fastest / ~2 ms)
//   dr (Decay Rate)    : 0–7    (0 = slowest,  7  = fastest)
//   sl (Sustain Level) : 0–7    (0 = silence,  7  = full volume)
//   sr (Sustain Rate)  : 0–31   (0 = hold indefinitely, 31 = fastest release)

#pragma once
#include <cstdint>
#include <cstring>

enum class SnesEnvState : uint8_t { Attack,
    Decay,
    Sustain,
    Release };

struct SnesVoiceState
{
    // BRR decoder
    const uint8_t* brrData = nullptr;
    int brrSize = 0;
    int loopOffset = 0; // byte offset of loop point within brrData
    int memPtr = 0; // current read position in brrData
    int headerCnt = 0; // samples remaining in current 9-byte block (0..16)
    int half = 0; // 0 = high nibble next, 1 = low nibble next
    int range = 0;
    int filter = 0;
    int endFlag = 0;
    int loopFlag = 0;

    // 12-entry decode ring buffer (SNES uses 12 for interpolation history)
    int16_t sampleBuf[12] {};
    int bufOffset = 0; // write head, wraps mod 12

    // Pitch / Gaussian interpolation
    int pitchReg = 0; // 14-bit 2.12 fixed-point pitch advance per DSP tick
    int gaussOffset = 0; // fractional pitch accumulator; integer part = samples to skip

    // ADSR envelope
    SnesEnvState envState = SnesEnvState::Release;
    int envx = 0; // 11-bit envelope (0..2047)
    int envCounter = 0; // rate-gate countdown
    int ar = 15;
    int dr = 7;
    int sl = 7;
    int sr = 26;

    // Hardware ENVCNT rate table (32 entries).
    // Each entry is the number of DSP ticks between envelope steps for that rate index.
    // Index 0 = never fires (hold), index 31 = fires every tick (fastest).
    // AR uses indices 0–15 (doubled: 2*ar+1). DR/SR use indices directly.
    static const int ENVCNT[32];

    // Zeros all decoder fields. Call before keyOn() to start a fresh note.
    void reset();

    // Called on MIDI note-on. Resets decoder state, pre-fills the Gaussian ring buffer
    // with warm-up ticks so interpolation starts cleanly, then enters Attack.
    // pitch is the 2.12 fixed-point pitch register. ADSR ranges: ar 0–15, dr 0–7, sl 0–7, sr 0–31.
    void keyOn (const uint8_t* brr, int size, int loopOff, int pitch, int attackRate, int decayRate, int sustainLevel, int sustainRate);

    // Called on MIDI note-off — begins Release phase
    void keyOff();
};
