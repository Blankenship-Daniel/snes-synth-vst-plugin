#pragma once
#include "PluginProcessor.h"
#include "VoiceMeterComponent.h"
#include "melatonin_inspector/melatonin_inspector.h"
#include <juce_audio_utils/juce_audio_utils.h>

class PluginEditor : public juce::AudioProcessorEditor
{
public:
    explicit PluginEditor (PluginProcessor&);
    ~PluginEditor() override;

    void paint (juce::Graphics&) override;
    void resized() override;

private:
    PluginProcessor& processorRef;

    juce::Label titleLabel_;
    VoiceMeterComponent voiceMeters_;
    juce::MidiKeyboardComponent keyboard_;
    juce::TextButton inspectButton { "Inspect" };
    std::unique_ptr<melatonin::Inspector> inspector;

    // ADSR controls
    juce::Slider arSlider_, drSlider_, slSlider_, srSlider_;
    juce::Label arLabel_, drLabel_, slLabel_, srLabel_;

    // Sample selector + SPC load button
    juce::ComboBox sampleSelector_;
    juce::TextButton loadSpcButton_ { "Load SPC..." };
    std::unique_ptr<juce::FileChooser> fileChooser_;

    // Octave shift controls (above keyboard)
    juce::TextButton octaveDownButton_ { "<" };
    juce::TextButton octaveUpButton_   { ">" };
    juce::Label      octaveLabel_;
    int currentOctave_ = 4;          // C4 = MIDI 48 as lowest visible key
    void shiftOctave (int delta);

    // Echo controls
    juce::Slider echoMixSlider_, echoDelaySlider_, echoFbSlider_;
    juce::Label echoMixLabel_, echoDelayLabel_, echoFbLabel_;

    // Attachments (declared after their components so they initialise correctly)
    using Attachment = juce::AudioProcessorValueTreeState::SliderAttachment;
    using CbAttachment = juce::AudioProcessorValueTreeState::ComboBoxAttachment;
    Attachment arAttachment_, drAttachment_, slAttachment_, srAttachment_;
    Attachment echoMixAttachment_, echoDelayAttachment_, echoFbAttachment_;
    // unique_ptr so it can be released when the ComboBox is repopulated for SPC samples
    std::unique_ptr<CbAttachment> sampleAttachment_;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (PluginEditor)
};
