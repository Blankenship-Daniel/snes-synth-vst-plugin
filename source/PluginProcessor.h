#pragma once

#include "BinaryData.h"
#include "SnesEchoProcessor.h"
#include "SnesSound.h"
#include "SnesVoice.h"
#include "SpcLoader.h"
#include <atomic>
#include <juce_audio_processors/juce_audio_processors.h>
#include <juce_audio_utils/juce_audio_utils.h>

#if (MSVC)
    #include "ipps.h"
#endif

class PluginProcessor : public juce::AudioProcessor
{
public:
    PluginProcessor();
    ~PluginProcessor() override;

    void prepareToPlay (double sampleRate, int samplesPerBlock) override;
    void releaseResources() override;

    bool isBusesLayoutSupported (const BusesLayout& layouts) const override;

    void processBlock (juce::AudioBuffer<float>&, juce::MidiBuffer&) override;

    juce::AudioProcessorEditor* createEditor() override;
    bool hasEditor() const override;

    const juce::String getName() const override;

    bool acceptsMidi() const override;
    bool producesMidi() const override;
    bool isMidiEffect() const override;
    double getTailLengthSeconds() const override;

    int getNumPrograms() override;
    int getCurrentProgram() override;
    void setCurrentProgram (int index) override;
    const juce::String getProgramName (int index) override;
    void changeProgramName (int index, const juce::String& newName) override;

    void getStateInformation (juce::MemoryBlock& destData) override;
    void setStateInformation (const void* data, int sizeInBytes) override;

    // Called by PluginEditor to wire up voice meters and virtual keyboard
    juce::MidiKeyboardState& getKeyboardState() noexcept { return keyboardState_; }
    float getVoiceLevel (int voiceIndex) const noexcept;
    SnesEnvState getVoicePhase (int voiceIndex) const noexcept;
    int getVoiceNote (int voiceIndex) const noexcept;
    juce::AudioProcessorValueTreeState& getApvts() noexcept { return apvts_; }

    // Load BRR samples from an SPC file and replace the current sound bank.
    // Call from the message thread only (e.g. a button click handler).
    // Returns the error string on failure, or an empty string on success.
    juce::String loadFromSpc (const juce::File& spcFile);

    // Select which SPC sample is active (0-based). Call from message thread.
    // Only valid after a successful loadFromSpc(); no-op otherwise.
    void setSpcSampleIndex (int index);
    int getSpcSampleCount() const noexcept { return static_cast<int> (spcSamples_.size()); }

private:
    static constexpr int kNumVoices = 8;
    void resetSynthState() noexcept;
    void activateSpcSample (int index); // swaps synth sound; call from message thread

    juce::Synthesiser synth_;
    SnesVoice* voices_[kNumVoices] {}; // observer ptrs — synth owns objects
    juce::MidiKeyboardState keyboardState_;
    juce::AudioProcessorValueTreeState apvts_;
    static juce::AudioProcessorValueTreeState::ParameterLayout createParameterLayout();

    int currentSoundIndex_ = 0; // 0 = EP (default), 1 = Organ
    SnesEchoProcessor echoProcessor_;

    std::vector<SpcSample> spcSamples_; // populated after a successful SPC load
    std::atomic<bool> inSpcMode_ { false }; // set true once SPC is loaded

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (PluginProcessor)
};
