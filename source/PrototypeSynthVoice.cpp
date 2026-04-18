#include "PrototypeSynthVoice.h"

#include <cmath>

bool PrototypeSynthVoice::canPlaySound (juce::SynthesiserSound* sound)
{
    return dynamic_cast<PrototypeSynthSound*> (sound) != nullptr;
}

void PrototypeSynthVoice::startNote (int midiNoteNumber,
                                     float velocity,
                                     juce::SynthesiserSound* /* sound */,
                                     int /* currentPitchWheelPosition */)
{
    const auto sampleRate = juce::jmax (1.0, getSampleRate());

    phase = 0.0;
    phaseDelta = juce::MidiMessage::getMidiNoteInHertz (midiNoteNumber) * twoPi / sampleRate;
    noteVelocity = juce::jlimit (0.0f, 1.0f, velocity);
    envelopeLevel = 0.0f;
    attackIncrement = 1.0f / juce::jmax (1.0f, attackTimeSeconds * static_cast<float> (sampleRate));
    releaseDecrement = 1.0f / juce::jmax (1.0f, releaseTimeSeconds * static_cast<float> (sampleRate));
    envelopeState = EnvelopeState::attack;
}

void PrototypeSynthVoice::stopNote (float /* velocity */, bool allowTailOff)
{
    if (allowTailOff && envelopeState != EnvelopeState::idle)
    {
        envelopeState = EnvelopeState::release;
        return;
    }

    clearCurrentNote();
    resetVoice();
}

void PrototypeSynthVoice::pitchWheelMoved (int /* newPitchWheelValue */)
{
}

void PrototypeSynthVoice::controllerMoved (int /* controllerNumber */, int /* newControllerValue */)
{
}

void PrototypeSynthVoice::renderNextBlock (juce::AudioBuffer<float>& outputBuffer,
                                           int startSample,
                                           int numSamples)
{
    if (envelopeState == EnvelopeState::idle)
        return;

    const auto channelCount = outputBuffer.getNumChannels();

    for (int sampleIndex = 0; sampleIndex < numSamples; ++sampleIndex)
    {
        const auto currentSample = static_cast<float> (std::sin (phase)) * noteVelocity * envelopeLevel * voiceLevel;

        for (int channel = 0; channel < channelCount; ++channel)
            outputBuffer.addSample (channel, startSample + sampleIndex, currentSample);

        phase += phaseDelta;

        if (phase >= twoPi)
            phase -= twoPi;

        advanceEnvelope();

        if (envelopeState == EnvelopeState::idle)
            break;
    }
}

void PrototypeSynthVoice::advanceEnvelope() noexcept
{
    switch (envelopeState)
    {
        case EnvelopeState::idle:
            break;

        case EnvelopeState::attack:
            envelopeLevel = juce::jmin (1.0f, envelopeLevel + attackIncrement);

            if (envelopeLevel >= 1.0f)
                envelopeState = EnvelopeState::sustain;

            break;

        case EnvelopeState::sustain:
            break;

        case EnvelopeState::release:
            envelopeLevel = juce::jmax (0.0f, envelopeLevel - releaseDecrement);

            if (envelopeLevel <= 0.0f)
            {
                clearCurrentNote();
                resetVoice();
            }

            break;
    }
}

void PrototypeSynthVoice::resetVoice() noexcept
{
    phase = 0.0;
    phaseDelta = 0.0;
    noteVelocity = 0.0f;
    envelopeLevel = 0.0f;
    envelopeState = EnvelopeState::idle;
}
