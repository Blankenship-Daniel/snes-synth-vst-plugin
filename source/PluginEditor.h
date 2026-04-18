#pragma once
#include "AdsrCurveComponent.h"
#include "AdsrPresetComponent.h"
#include "PluginProcessor.h"
#include "VoiceMeterComponent.h"
#include "melatonin_inspector/melatonin_inspector.h"
#include <juce_audio_utils/juce_audio_utils.h>

// PluginEditor — SNES-themed plugin UI (580×560 px).
//
// Layout (top → bottom):
//   Title bar      : "SNES Synth" label + "S-DSP · SPC700" chip subtitle
//   Voice section  : VoiceMeterComponent — 8 lanes, each shows phase dot, level bar, note name
//   ADSR section   : preset strip (AdsrPresetComponent) + live curve (AdsrCurveComponent)
//                    + AR/DR/SL/SR rotary knobs colour-coded to SNES controller buttons
//   Echo section   : Mix / Delay / Feedback rotary knobs
//   Keyboard row   : octave-down/up buttons + MidiKeyboardComponent + sample selector +
//                    "Load SPC..." button
//
// The colour palette (kBg*, kPhosphor, kSnes*) is defined as static constexpr members so
// it can be referenced consistently across paint(), drawSection(), and widget setup in the
// constructor. SNES controller button colours map ADSR phases: Y=Attack, B=Decay,
// X=Sustain, A=Release — matching both the knob fill colours and the phase dots in the
// voice meters.
//
// All UI work happens on the message thread. No audio-thread calls are made here;
// voice data is read via atomic getters on PluginProcessor.
class PluginEditor : public juce::AudioProcessorEditor
{
public:
    explicit PluginEditor (PluginProcessor&);
    ~PluginEditor() override;

    void paint (juce::Graphics&) override;
    void resized() override;

private:
    // ── SNES colour palette ────────────────────────────────────────────────
    static constexpr juce::uint32 kBgChassis = 0xff1c1c2a;
    static constexpr juce::uint32 kBgPanel = 0xff222236;
    static constexpr juce::uint32 kBgInset = 0xff14141f;
    static constexpr juce::uint32 kBorder = 0xff3a3a5c;
    static constexpr juce::uint32 kBorderHi = 0xff5050a0;
    static constexpr juce::uint32 kPhosphor = 0xff39ff8a;
    static constexpr juce::uint32 kPhosphorDm = 0xff1a7a3e;
    static constexpr juce::uint32 kTextDim = 0xff6060a0;
    static constexpr juce::uint32 kTextMid = 0xff9090cc;
    static constexpr juce::uint32 kTextHi = 0xffc0c0ff;
    // SNES controller button colours → ADSR phase mapping
    static constexpr juce::uint32 kSnesY = 0xffc0a000; // Y = yellow  (Attack)
    static constexpr juce::uint32 kSnesB = 0xffb040a0; // B = purple  (Decay)
    static constexpr juce::uint32 kSnesX = 0xff4070c0; // X = blue    (Sustain)
    static constexpr juce::uint32 kSnesA = 0xffb04040; // A = red     (Release)

    // ── Section panel bounds (set in resized, used in paint) ───────────────
    juce::Rectangle<int> voiceSectionBounds_;
    juce::Rectangle<int> adsrSectionBounds_;
    juce::Rectangle<int> echoSectionBounds_;

    void drawSection (juce::Graphics&, juce::Rectangle<int> bounds, const juce::String& title, juce::Colour accent) const;

    // ── Components ─────────────────────────────────────────────────────────
    PluginProcessor& processorRef;

    juce::Label titleLabel_;
    juce::Label chipLabel_; // "S-DSP · SPC700" subtitle
    VoiceMeterComponent voiceMeters_;
    juce::MidiKeyboardComponent keyboard_;

#if JUCE_DEBUG
    juce::TextButton inspectButton { "Inspect" };
    std::unique_ptr<melatonin::Inspector> inspector;
#endif

    // ADSR preset strip + controls + live envelope curve
    AdsrPresetComponent presetStrip_;
    AdsrCurveComponent adsrCurve_;
    juce::Slider arSlider_, drSlider_, slSlider_, srSlider_;
    juce::Label arLabel_, drLabel_, slLabel_, srLabel_;

    // Sample selector + SPC load button
    juce::ComboBox sampleSelector_;
    juce::TextButton loadSpcButton_ { "Load SPC..." };
    std::unique_ptr<juce::FileChooser> fileChooser_;

    // Octave shift controls
    juce::TextButton octaveDownButton_ { "<" };
    juce::TextButton octaveUpButton_ { ">" };
    juce::Label octaveLabel_;
    int currentOctave_ = 4;
    void shiftOctave (int delta);

    // Echo controls
    juce::Slider echoMixSlider_, echoDelaySlider_, echoFbSlider_;
    juce::Label echoMixLabel_, echoDelayLabel_, echoFbLabel_;

    // Attachments (declared after their components)
    using Attachment = juce::AudioProcessorValueTreeState::SliderAttachment;
    using CbAttachment = juce::AudioProcessorValueTreeState::ComboBoxAttachment;
    Attachment arAttachment_, drAttachment_, slAttachment_, srAttachment_;
    Attachment echoMixAttachment_, echoDelayAttachment_, echoFbAttachment_;
    std::unique_ptr<CbAttachment> sampleAttachment_;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (PluginEditor)
};
