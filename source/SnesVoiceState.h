// SnesVoiceState.h
// Per-voice SNES DSP decoder state.
// No JUCE dependency.

#pragma once
#include <cstdint>
#include <cstring>

enum class SnesEnvState : uint8_t { Attack, Decay, Sustain, Release };

struct SnesVoiceState
{
    // BRR decoder
    const uint8_t* brrData   = nullptr;
    int brrSize              = 0;
    int loopOffset           = 0;   // byte offset of loop point within brrData
    int memPtr               = 0;   // current read position in brrData
    int headerCnt            = 0;   // samples remaining in current 9-byte block (0..16)
    int half                 = 0;   // 0 = high nibble next, 1 = low nibble next
    int range                = 0;
    int filter               = 0;
    int endFlag              = 0;
    int loopFlag             = 0;

    // 12-entry decode ring buffer (SNES uses 12 for interpolation history)
    int16_t sampleBuf[12]   {};
    int bufOffset            = 0;   // write head, wraps mod 12

    // Pitch / Gaussian interpolation
    int pitchReg             = 0;   // 14-bit 2.12 fixed-point pitch advance per DSP tick
    int gaussOffset          = 0;   // fractional pitch accumulator; integer part = samples to skip

    // ADSR envelope
    SnesEnvState envState    = SnesEnvState::Release;
    int envx                 = 0;   // 11-bit envelope (0..2047)
    int envCounter           = 0;   // rate-gate countdown
    int ar                   = 15;
    int dr                   = 7;
    int sl                   = 7;
    int sr                   = 26;

    // Hardware ENVCNT rate table (32 entries)
    static const int ENVCNT[32];

    void reset();

    // Called on MIDI note-on
    void keyOn(const uint8_t* brr, int size, int loopOff, int pitch,
               int attackRate, int decayRate, int sustainLevel, int sustainRate);

    // Called on MIDI note-off — begins Release phase
    void keyOff();
};
