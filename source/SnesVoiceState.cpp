// SnesVoiceState.cpp
// Implements SnesVoiceState methods and defines the ENVCNT hardware table.

#include "SnesVoiceState.h"

// ---------------------------------------------------------------------------
// Hardware ENVCNT rate table — exact values from C700DSP.cpp (SNES hardware).
// 32 entries, indexed by the 5-bit rate field used by ADSR/GAIN registers.
// ---------------------------------------------------------------------------
const int SnesVoiceState::ENVCNT[32] =
{
    0x0000, 0x000F, 0x0014, 0x0018, 0x001E, 0x0028, 0x0030, 0x003C,
    0x0050, 0x0060, 0x0078, 0x00A0, 0x00C0, 0x00F0, 0x0140, 0x0180,
    0x01E0, 0x0280, 0x0300, 0x03C0, 0x0500, 0x0600, 0x0780, 0x0A00,
    0x0C00, 0x0F00, 0x1400, 0x1800, 0x1E00, 0x2800, 0x3C00, 0x7800
};

// ---------------------------------------------------------------------------
// reset() — zero all fields, voice goes silent in Release state.
// ---------------------------------------------------------------------------
void SnesVoiceState::reset()
{
    brrData    = nullptr;
    brrSize    = 0;
    loopOffset = 0;
    memPtr     = 0;
    headerCnt  = 0;
    half       = 0;
    range      = 0;
    filter     = 0;
    endFlag    = 0;
    loopFlag   = 0;

    std::memset(sampleBuf, 0, sizeof(sampleBuf));
    bufOffset  = 0;

    pitchReg   = 0;
    gaussOffset = 0;

    envState   = SnesEnvState::Release;
    envx       = 0;
    envCounter = 0;
    ar         = 15;
    dr         = 7;
    sl         = 7;
    sr         = 26;
}

// ---------------------------------------------------------------------------
// keyOn() — configure the voice and start the Attack phase.
// gaussOffset is pre-loaded to (3*0x1000 - pitchReg) so that after the first
// gaussOffset += pitchReg in the render loop the value reaches exactly 3*0x1000,
// causing the while loop to fire exactly 3 BRR decodes as warm-up before the
// first output sample — matching SNES hardware behaviour.
// ---------------------------------------------------------------------------
void SnesVoiceState::keyOn(const uint8_t* brr, int size, int loopOff, int pitch,
                            int attackRate, int decayRate, int sustainLevel, int sustainRate)
{
    // BRR source
    brrData    = brr;
    brrSize    = size;
    loopOffset = loopOff;
    pitchReg   = pitch;

    // Reset BRR decoder
    memPtr    = 0;
    headerCnt = 0;
    half      = 0;
    bufOffset = 0;
    std::memset(sampleBuf, 0, sizeof(sampleBuf));

    // ADSR parameters
    ar = attackRate;
    dr = decayRate;
    sl = sustainLevel;
    sr = sustainRate;

    // Envelope — start of Attack
    envState   = SnesEnvState::Attack;
    envx       = 0;
    envCounter = 0;

    // Pre-fill Gaussian interpolation offset so that exactly 3 BRR decodes fire
    // before the first output sample.  On the first render tick gaussOffset is
    // incremented by pitchReg before the while loop, so initialise to
    // (3*0x1000 - pitchReg) to make the post-increment value exactly 3*0x1000.
    // Clamp to zero for extremely high-pitched notes where pitchReg > 3*0x1000.
    gaussOffset = 3 * 0x1000 - pitchReg;
    if (gaussOffset < 0) gaussOffset = 0;
}

// ---------------------------------------------------------------------------
// keyOff() — trigger Release phase on note-off.
// ---------------------------------------------------------------------------
void SnesVoiceState::keyOff()
{
    envState = SnesEnvState::Release;
}
