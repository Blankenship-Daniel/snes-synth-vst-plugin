// SnesVoice.cpp
// SNES DSP voice engine — BRR decode, Gaussian interpolation, ADSR envelope.
// Hardware behaviour cross-checked against:
//   - reference/C700/C700DSP.cpp  (filter macros, ENVCNT table)
//   - reference/ares/ares/sfc/dsp/brr.cpp  (filter arithmetic, ring-buffer layout)

#include "SnesVoice.h"
#include <algorithm>

// ---------------------------------------------------------------------------
// Constructor
// ---------------------------------------------------------------------------

SnesVoice::SnesVoice() = default;

void SnesVoice::reset() noexcept
{
    clearCurrentNote();
    resetVoiceState (false);
}

// ---------------------------------------------------------------------------
// canPlaySound
// ---------------------------------------------------------------------------

bool SnesVoice::canPlaySound (juce::SynthesiserSound* sound)
{
    return dynamic_cast<SnesSound*> (sound) != nullptr;
}

// ---------------------------------------------------------------------------
// startNote
// ---------------------------------------------------------------------------

void SnesVoice::startNote (int midiNoteNumber, float velocity, juce::SynthesiserSound* sound, int currentPitchWheelPosition)
{
    auto* snesSound = dynamic_cast<SnesSound*> (sound);
    if (snesSound == nullptr)
        return;

    velocity_ = velocity;

    // Initialise pitch bend from current wheel position so notes start in tune
    float semitones = (currentPitchWheelPosition - 8192) / 8192.0f * 2.0f;
    pitchBendRatio_ = std::pow (2.0f, semitones / 12.0f);

    resamplerL_.reset();
    resamplerR_.reset();
    voiceDied_ = false;
    lastOutputL_ = 0.0f;
    lastOutputR_ = 0.0f;
    envelopeLevel_.store (0.0f, std::memory_order_relaxed);

    basePitchReg_ = computePitchReg (midiNoteNumber,
        snesSound->getSampleRate(),
        snesSound->getRootNote());
    int pitch = std::clamp (static_cast<int> (basePitchReg_ * pitchBendRatio_), 0, 0x3FFF);

    state_.keyOn (snesSound->getBrrData(), snesSound->getBrrSize(), snesSound->getLoopOffset(), pitch, snesSound->getAR(), snesSound->getDR(), snesSound->getSL(), snesSound->getSR());
}

// ---------------------------------------------------------------------------
// pitchWheelMoved
// ---------------------------------------------------------------------------

void SnesVoice::pitchWheelMoved (int newPosition)
{
    // Standard ±2 semitone range; applied at the start of every renderNextBlock
    float semitones = (newPosition - 8192) / 8192.0f * 2.0f;
    pitchBendRatio_ = std::pow (2.0f, semitones / 12.0f);
}

// ---------------------------------------------------------------------------
// stopNote
// ---------------------------------------------------------------------------

void SnesVoice::stopNote (float, bool allowTailOff)
{
    if (allowTailOff)
    {
        state_.keyOff();
    }
    else
    {
        beginHardStopTransition();
        resetVoiceState (true);
        clearCurrentNote();
    }
}

// ---------------------------------------------------------------------------
// renderNextBlock
// ---------------------------------------------------------------------------

void SnesVoice::renderNextBlock (juce::AudioBuffer<float>& outputBuffer,
    int startSample,
    int numSamples)
{
    if (!isVoiceActive() || state_.brrData == nullptr)
        return;

    // Apply current pitch-bend ratio each block
    state_.pitchReg = std::clamp (static_cast<int> (basePitchReg_ * pitchBendRatio_), 0, 0x3FFF);

    double hostRate = getSampleRate();
    double speedRatio = 32000.0 / hostRate; // ratio < 1 for typical host rates

    // How many new 32 kHz samples we need on top of whatever is already buffered
    int n32k = static_cast<int> (std::ceil (numSamples * speedRatio)) + 8 - leftoverSamples_;
    if (n32k < 0)
        n32k = 0;
    if (leftoverSamples_ + n32k > kInternalBufSize)
        n32k = kInternalBufSize - leftoverSamples_;

    // Render new 32 kHz samples starting after any unconsumed leftover samples
    render32kHz (n32k);
    int totalAvailable = leftoverSamples_ + n32k;

    // Resample 32 kHz buffers → host rate, adding into output
    auto* outL = outputBuffer.getWritePointer (0, startSample);
    int consumed = resamplerL_.processAdding (speedRatio, internalBufL_, outL, numSamples, 1.0f);

    float* outR = nullptr;

    if (outputBuffer.getNumChannels() > 1)
    {
        outR = outputBuffer.getWritePointer (1, startSample);
        resamplerR_.processAdding (speedRatio, internalBufR_, outR, numSamples, 1.0f);
    }

    // Track how many 32 kHz samples were consumed and shift any remainder to front
    // (consumed comes from the L resampler return value; R consumes the same amount)
    if (consumed > totalAvailable)
        consumed = totalAvailable;
    leftoverSamples_ = totalAvailable - consumed;
    if (leftoverSamples_ > 0)
    {
        std::memmove (internalBufL_, internalBufL_ + consumed, leftoverSamples_ * sizeof (float));
        std::memmove (internalBufR_, internalBufR_ + consumed, leftoverSamples_ * sizeof (float));
    }

    addTransitionToOutput (outL, outR, numSamples);

    envelopeLevel_.store (static_cast<float> (state_.envx) / 2047.0f,
        std::memory_order_relaxed);
    envPhase_.store (static_cast<int> (state_.envState), std::memory_order_relaxed);
    midiNote_.store (getCurrentlyPlayingNote(), std::memory_order_relaxed);

    if (voiceDied_)
    {
        clearCurrentNote();
        resetVoiceState (false);
    }
}

// ---------------------------------------------------------------------------
// computePitchReg
// ---------------------------------------------------------------------------

int SnesVoice::computePitchReg (int midiNote, double brrSampleRate, int rootNote) const
{
    double freq = 440.0 * std::pow (2.0, (midiNote - 69) / 12.0);
    double rootFreq = 440.0 * std::pow (2.0, (rootNote - 69) / 12.0);
    // $1000 = playback at brrSampleRate. Scale by frequency ratio.
    double pitchD = (brrSampleRate / 32000.0) * 0x1000 * (freq / rootFreq);
    return static_cast<int> (std::clamp (pitchD, 0.0, 16383.0));
}

// ---------------------------------------------------------------------------
// decodeBrrNibble
//
// One call decodes ONE nibble (one ADPCM sample) and stores it in the ring
// buffer.  Hardware-accurate filter arithmetic cross-checked against:
//   C700 filter macros and ares brr.cpp filter cases.
//
// Filter coefficient reference (for raw 16-bit stored samples):
//   Filter 1: p1 * 15/16        => p1 - (p1 >> 4)
//   Filter 2: p1 * 61/32 - p2 * 15/16
//             => 2*p1 - (p1*3 >> 5) - p2 + (p2 >> 4)
//   Filter 3: p1 * 115/64 - p2 * 13/16
//             => 2*p1 - (p1*13 >> 6) - p2 + (p2*3 >> 4)
//   (Ares pre-halves p2 before its switch; C700 macros use the raw values
//    directly — both express the same hardware multipliers.)
// ---------------------------------------------------------------------------

void SnesVoice::decodeBrrNibble()
{
    auto& s = state_;

    // If no samples left in current block, read new header
    if (s.headerCnt == 0)
    {
        if (s.memPtr >= s.brrSize)
        {
            voiceDied_ = true;
            return;
        }

        uint8_t header = s.brrData[s.memPtr];
        s.range = header >> 4;
        s.filter = (header >> 2) & 3;
        s.loopFlag = (header >> 1) & 1;
        s.endFlag = header & 1;
        s.memPtr++;
        s.headerCnt = 16; // 16 nibbles = 16 samples per 9-byte block
        s.half = 0;
    }

    // Read the current byte's nibble
    if (s.memPtr >= s.brrSize)
    {
        voiceDied_ = true;
        return;
    }

    int nibble;
    if (s.half == 0)
    {
        nibble = (s.brrData[s.memPtr] >> 4) & 0xF;
    }
    else
    {
        nibble = s.brrData[s.memPtr] & 0xF;
        s.memPtr++;
    }
    s.half ^= 1;
    s.headerCnt--;

    // Sign-extend nibble from 4-bit to int: maps 0..7 → 0..7, 8..15 → -8..-1
    int samp = (nibble ^ 8) - 8;

    // Apply range shift (hardware: shift left by range, then arithmetic right by 1)
    if (s.range <= 12)
        samp = (samp << s.range) >> 1;
    else
        samp = (samp >> 3) & ~0x7FF; // range > 12: clamp behaviour per hardware

    // Retrieve previous two decoded samples from ring buffer for IIR filter
    int p1 = s.sampleBuf[(s.bufOffset - 1 + 12) % 12];
    int p2 = s.sampleBuf[(s.bufOffset - 2 + 12) % 12];

    // Apply IIR prediction filter (hardware-accurate integer arithmetic)
    switch (s.filter)
    {
        case 0:
            break;

        case 1:
            // p1 * 15/16
            samp += p1 - (p1 >> 4);
            break;

        case 2:
            // p1 * 61/32 - p2 * 15/16
            samp += 2 * p1 - (p1 * 3 >> 5) - p2 + (p2 >> 4);
            break;

        case 3:
            // p1 * 115/64 - p2 * 13/16
            samp += 2 * p1 - (p1 * 13 >> 6) - p2 + (p2 * 3 >> 4);
            break;
    }

    // Clamp to signed 16-bit then force bit 0 = 0 (SNES hardware behaviour)
    samp = std::clamp (samp, -32768, 32767) & ~1;

    // Store in ring buffer
    s.sampleBuf[s.bufOffset] = static_cast<int16_t> (samp);
    s.bufOffset = (s.bufOffset + 1) % 12;

    // Handle end/loop flags at block boundary (when headerCnt just hit 0)
    if (s.headerCnt == 0)
    {
        if (s.endFlag)
        {
            if (s.loopFlag && s.loopOffset < s.brrSize)
            {
                s.memPtr = s.loopOffset;
                s.headerCnt = 0; // will re-read header on next call
            }
            else
            {
                voiceDied_ = true;
            }
        }
    }
}

// ---------------------------------------------------------------------------
// gaussianInterp
//
// 4-tap Gaussian interpolation.  The Gaussian table has 512 entries; we index
// it at four symmetric offsets around the fractional pitch position.
//
// Ring-buffer read convention (newest sample at bufOffset-1):
//   s0 = bufOffset-4  (oldest of the four)
//   s1 = bufOffset-3
//   s2 = bufOffset-2
//   s3 = bufOffset-1  (newest)
//
// Table index (idx = 0..255) comes from the upper 8 bits of the fractional
// pitch accumulator (bits 4..11 of gaussOffset).
// ---------------------------------------------------------------------------

int SnesVoice::gaussianInterp() const
{
    const auto& s = state_;
    const auto& g = getSnesGaussian().table;

    int idx = (s.gaussOffset >> 4) & 0xFF;

    // 4-tap Gaussian blend — ring buffer read-back from current write head
    int off = s.bufOffset; // write head; newest sample is at off-1

    int s0 = s.sampleBuf[(off - 4 + 12) % 12];
    int s1 = s.sampleBuf[(off - 3 + 12) % 12];
    int s2 = s.sampleBuf[(off - 2 + 12) % 12];
    int s3 = s.sampleBuf[(off - 1 + 12) % 12];

    int out = (static_cast<int> (g[0x0FF - idx]) * s0) >> 11;
    out += (static_cast<int> (g[0x1FF - idx]) * s1) >> 11;
    out += (static_cast<int> (g[0x100 + idx]) * s2) >> 11;
    out = static_cast<int16_t> (out); // hardware clips intermediate value here
    out += (static_cast<int> (g[0x000 + idx]) * s3) >> 11;

    return std::clamp (out, -32768, 32767);
}

// ---------------------------------------------------------------------------
// tickEnvelope
//
// Advances the ADSR envelope by one DSP tick (one 32 kHz sample).
// Returns false when the voice has fully decayed and should be silenced.
//
// Rate gate: each rate index maps to an ENVCNT countdown value; the envelope
// level is only updated when the counter expires.
// ---------------------------------------------------------------------------

bool SnesVoice::tickEnvelope()
{
    auto& s = state_;

    // Release is handled inline (no rate-table lookup needed)
    if (s.envState == SnesEnvState::Release)
    {
        s.envx -= 8;
        if (s.envx <= 0)
        {
            s.envx = 0;
            return false;
        }
        return true;
    }

    // Determine current rate index for the ENVCNT table
    int rate = 0;
    switch (s.envState)
    {
        case SnesEnvState::Attack:
            // ENVCNT table is ordered shortest-to-longest (index 0 = fastest), which is
            // the opposite of the SNES hardware rate numbering. Subtract from 31 to invert.
            // AR=15 → rate=1 (ENVCNT=15, ~1ms), AR=0 → rate=31 (ENVCNT=30720, ~57s).
            rate = 31 - s.ar * 2;
            break;
        case SnesEnvState::Decay:
            // DR=7 → rate=16 (ENVCNT=480), DR=0 → rate=30 (ENVCNT=15360).
            rate = 30 - s.dr * 2;
            break;
        case SnesEnvState::Sustain:
            // SR=31 → rate=0 (fires every sample), SR=0 → rate=31 (hold).
            rate = 31 - s.sr;
            break;
        case SnesEnvState::Release:
            break; // handled above — unreachable here
    }

    // Rate gate: only update every ENVCNT[rate] ticks
    if (s.envCounter > 0)
    {
        s.envCounter--;
        return true;
    }
    s.envCounter = SnesVoiceState::ENVCNT[rate];

    switch (s.envState)
    {
        case SnesEnvState::Attack:
            if (s.ar == 15)
                s.envx += 1024;
            else
                s.envx += 32;
            if (s.envx >= 2047)
            {
                s.envx = 2047;
                s.envState = SnesEnvState::Decay;
            }
            break;

        case SnesEnvState::Decay:
            s.envx--;
            s.envx -= s.envx >> 8;
            if ((s.envx >> 8) <= s.sl)
                s.envState = SnesEnvState::Sustain;
            break;

        case SnesEnvState::Sustain:
            s.envx--;
            s.envx -= s.envx >> 8;
            if (s.envx <= 0)
            {
                s.envx = 0;
                return false;
            }
            break;

        case SnesEnvState::Release:
            break; // unreachable here
    }

    return true;
}

// ---------------------------------------------------------------------------
// render32kHz
//
// Renders nSamples of audio at the SNES native 32 kHz rate into internalBufL_
// and internalBufR_.  Each sample:
//   1. Ticks the ADSR envelope.
//   2. Advances the pitch accumulator; for each full 0x1000 step, one BRR
//      nibble is decoded into the ring buffer.
//   3. Applies 4-tap Gaussian interpolation using the fractional pitch offset.
//   4. Scales by the 11-bit envelope value.
// Both channels receive the same signal (no per-voice panning yet).
// ---------------------------------------------------------------------------

void SnesVoice::render32kHz (int nSamples)
{
    auto& s = state_;
    constexpr float kScale = 1.0f / 32768.0f;

    // Write new samples after any unconsumed leftover samples already in the buffer
    const int writeOffset = leftoverSamples_;

    for (int i = 0; i < nSamples; ++i)
    {
        const int bi = writeOffset + i;

        if (voiceDied_)
        {
            internalBufL_[bi] = 0.0f;
            internalBufR_[bi] = 0.0f;
            continue;
        }

        // Tick ADSR envelope
        bool alive = tickEnvelope();
        if (!alive)
        {
            voiceDied_ = true;
            internalBufL_[bi] = 0.0f;
            internalBufR_[bi] = 0.0f;
            continue;
        }

        // Advance pitch counter; decode BRR nibbles when integer part advances.
        // Each full 0x1000 advance = one new decoded sample.
        s.gaussOffset += s.pitchReg;

        while (s.gaussOffset >= 0x1000)
        {
            s.gaussOffset -= 0x1000;
            decodeBrrNibble();
            if (voiceDied_)
                break;
        }

        if (voiceDied_)
        {
            internalBufL_[bi] = 0.0f;
            internalBufR_[bi] = 0.0f;
            continue;
        }

        // Gaussian interpolation
        int sample = gaussianInterp();

        // Apply 11-bit envelope scale
        sample = (sample * s.envx) >> 11;

        // Symmetric stereo (both channels equal — no per-voice panning)
        float out = static_cast<float> (sample) * kScale * velocity_;
        internalBufL_[bi] = out;
        internalBufR_[bi] = out;
        lastOutputL_ = out;
        lastOutputR_ = out;
    }
}

void SnesVoice::beginHardStopTransition() noexcept
{
    transitionL_ = lastOutputL_;
    transitionR_ = lastOutputR_;
    transitionSamplesRemaining_ = kTransitionLengthSamples;
}

void SnesVoice::resetVoiceState (bool keepTransition) noexcept
{
    state_.reset();
    voiceDied_ = false;
    resamplerL_.reset();
    resamplerR_.reset();
    leftoverSamples_ = 0;
    envelopeLevel_.store (0.0f, std::memory_order_relaxed);
    lastOutputL_ = 0.0f;
    lastOutputR_ = 0.0f;

    if (!keepTransition)
    {
        transitionL_ = 0.0f;
        transitionR_ = 0.0f;
        transitionSamplesRemaining_ = 0;
    }
}

void SnesVoice::addTransitionToOutput (float* outL, float* outR, int numSamples) noexcept
{
    for (int sampleIndex = 0;
        sampleIndex < numSamples && transitionSamplesRemaining_ > 0;
        ++sampleIndex)
    {
        const auto currentTransitionL = transitionL_;
        const auto currentTransitionR = transitionR_;

        outL[sampleIndex] += currentTransitionL;

        if (outR != nullptr)
            outR[sampleIndex] += currentTransitionR;

        --transitionSamplesRemaining_;

        if (transitionSamplesRemaining_ <= 0)
        {
            transitionL_ = 0.0f;
            transitionR_ = 0.0f;
            break;
        }

        const auto decay = static_cast<float> (transitionSamplesRemaining_)
                           / static_cast<float> (transitionSamplesRemaining_ + 1);
        transitionL_ *= decay;
        transitionR_ *= decay;
    }
}
