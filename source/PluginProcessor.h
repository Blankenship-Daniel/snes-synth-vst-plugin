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

// PluginProcessor — top-level AudioProcessor for the SNES Synth AU/VST plugin.
//
// Owns:
//   - juce::Synthesiser with 8 SnesVoice instances (the SNES had 8 hardware voices)
//   - SnesEchoProcessor applied post-mix at host sample rate
//   - APVTS (AudioProcessorValueTreeState) for all automatable parameters
//
// APVTS parameter IDs and ranges:
//   "ar"              int  0–15   Attack rate  (0=slow, 15=~2 ms)
//   "dr"              int  0–7    Decay rate   (0=slow, 7=fast)
//   "sl"              int  0–7    Sustain level (0=silence, 7=full)
//   "sr"              int  0–31   Sustain/release rate (0=hold, 31=fastest)
//   "echoMix"         float 0–1   Wet/dry mix for echo
//   "echoDelay"       float 0–240 Delay time in milliseconds
//   "echoFeedback"    float 0–1   Echo feedback level
//   "sampleSelect"    int  1-based ComboBox index (1=EP, 2=Organ, or SPC samples)
//
// Thread safety:
//   Audio thread  : processBlock(), prepareToPlay(), releaseResources()
//   Message thread: loadFromSpc(), setSpcSampleIndex(), createEditor()
//   Any thread    : getVoiceLevel(), getVoicePhase(), getVoiceNote() (atomic reads)
//                   getKeyboardState(), getApvts(), getSpcSampleCount()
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
