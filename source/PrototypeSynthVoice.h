#pragma once

#include "PrototypeSynthSound.h"

#include <juce_audio_basics/juce_audio_basics.h>

class PrototypeSynthVoice : public juce::SynthesiserVoice
{
public:
    bool canPlaySound (juce::SynthesiserSound* sound) override;

    void startNote (int midiNoteNumber,
                    float velocity,
                    juce::SynthesiserSound* sound,
                    int currentPitchWheelPosition) override;

    void stopNote (float velocity, bool allowTailOff) override;
    void pitchWheelMoved (int newPitchWheelValue) override;
    void controllerMoved (int controllerNumber, int newControllerValue) override;

    void renderNextBlock (juce::AudioBuffer<float>& outputBuffer,
                          int startSample,
                          int numSamples) override;

private:
    enum class EnvelopeState
    {
        idle,
        attack,
        sustain,
        release
    };

    void advanceEnvelope() noexcept;
    void resetVoice() noexcept;

    static constexpr double twoPi = juce::MathConstants<double>::twoPi;
    static constexpr float attackTimeSeconds = 0.005f;
    static constexpr float releaseTimeSeconds = 0.12f;
    static constexpr float voiceLevel = 0.12f;

    double phase = 0.0;
    double phaseDelta = 0.0;
    float noteVelocity = 0.0f;
    float envelopeLevel = 0.0f;
    float attackIncrement = 0.0f;
    float releaseDecrement = 0.0f;
    EnvelopeState envelopeState = EnvelopeState::idle;
};
