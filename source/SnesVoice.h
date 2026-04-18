#pragma once
#include "SnesGaussian.h"
#include "SnesSound.h"
#include "SnesVoiceState.h"
#include <atomic>
#include <cmath>
#include <juce_audio_basics/juce_audio_basics.h>

// SnesVoice — one SNES S-DSP voice (PluginProcessor owns a pool of 8).
//
// Render pipeline per processBlock() call:
//   1. Compute how many 32 kHz ticks are needed to fill the host-rate block.
//   2. render32kHz() decodes BRR, applies Gaussian interpolation and ADSR for
//      each tick, writing into internalBufL_/R_.
//   3. LagrangeInterpolator resamples 32 kHz → host rate into the output buffer.
//   4. Any unconsumed 32 kHz samples are kept in leftoverSamples_ for the next block.
//
// Voice lifecycle:
//   MIDI note-on  → startNote()  → state_.keyOn(), renders until ADSR reaches Release tail
//   MIDI note-off → stopNote()   → state_.keyOff(), voice finishes Release then dies
//   Voice stolen  → stopNote(allowTailOff=false) → beginHardStopTransition() (32-sample fade)
//
// Thread safety:
//   renderNextBlock(), startNote(), stopNote() — called on the audio thread.
//   getEnvelopeLevel(), getEnvPhase(), getMidiNote() — safe to call from any thread
//   (written on audio thread via relaxed atomics, read on message thread for metering).
class SnesVoice : public juce::SynthesiserVoice
{
public:
    SnesVoice();

    // Zeros all DSP state and stops any in-progress note. Safe to call before
    // prepareToPlay() or between notes. Not RT-safe — call only from the audio thread.
    void reset() noexcept;

    bool canPlaySound (juce::SynthesiserSound* sound) override;

    void startNote (int midiNoteNumber, float velocity, juce::SynthesiserSound* sound, int currentPitchWheelPosition) override;

    void stopNote (float velocity, bool allowTailOff) override;

    void pitchWheelMoved (int newPosition) override;
    void controllerMoved (int, int) override {}

    void renderNextBlock (juce::AudioBuffer<float>& outputBuffer,
        int startSample,
        int numSamples) override;

    // Called on message thread by VoiceMeterComponent (atomic reads are safe)
    float getEnvelopeLevel() const noexcept
    {
        return static_cast<float> (envelopeLevel_.load (std::memory_order_relaxed));
    }

    SnesEnvState getEnvPhase() const noexcept
    {
        return static_cast<SnesEnvState> (envPhase_.load (std::memory_order_relaxed));
    }

    int getMidiNote() const noexcept
    {
        return midiNote_.load (std::memory_order_relaxed);
    }

private:
    SnesVoiceState state_;
    std::atomic<float> envelopeLevel_ { 0.0f };
    std::atomic<int> envPhase_ { static_cast<int> (SnesEnvState::Release) };
    std::atomic<int> midiNote_ { -1 };

    float velocity_ = 1.0f; // set on startNote, applied in render32kHz
    int basePitchReg_ = 0; // pitchReg without pitch-bend
    float pitchBendRatio_ = 1.0f; // updated by pitchWheelMoved

    juce::LagrangeInterpolator resamplerL_;
    juce::LagrangeInterpolator resamplerR_;

    static constexpr int kInternalBufSize = 4096;
    float internalBufL_[kInternalBufSize] {};
    float internalBufR_[kInternalBufSize] {};
    int leftoverSamples_ = 0; // unconsumed 32 kHz samples carried over from the previous block

    bool voiceDied_ = false;
    float lastOutputL_ = 0.0f;
    float lastOutputR_ = 0.0f;
    float transitionL_ = 0.0f;
    float transitionR_ = 0.0f;
    int transitionSamplesRemaining_ = 0;

    static constexpr int kTransitionLengthSamples = 32;

    // Compute pitch register from MIDI note and sound metadata
    int computePitchReg (int midiNote, double brrSampleRate, int rootNote) const;

    // Render nSamples at 32 kHz into internalBufL/R
    void render32kHz (int nSamples);

    // Decode next ADPCM nibble from BRR stream → 16-bit PCM stored in ring buffer
    void decodeBrrNibble();

    // 4-tap Gaussian interpolation using state_.gaussOffset and sampleBuf ring
    int gaussianInterp() const;

    // Advance ADSR one tick; returns false when voice should die
    bool tickEnvelope();

    void beginHardStopTransition() noexcept;
    void resetVoiceState (bool keepTransition) noexcept;
    void addTransitionToOutput (float* outL, float* outR, int numSamples) noexcept;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (SnesVoice)
};
