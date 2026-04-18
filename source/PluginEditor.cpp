#include "PluginEditor.h"

PluginEditor::PluginEditor (PluginProcessor& p)
    : AudioProcessorEditor (&p), processorRef (p), keyboard_ (p.getKeyboardState(), juce::MidiKeyboardComponent::horizontalKeyboard), arAttachment_ (p.getApvts(), "ar", arSlider_), drAttachment_ (p.getApvts(), "dr", drSlider_), slAttachment_ (p.getApvts(), "sl", slSlider_), srAttachment_ (p.getApvts(), "sr", srSlider_), echoMixAttachment_ (p.getApvts(), "echoMix", echoMixSlider_), echoDelayAttachment_ (p.getApvts(), "echoDelay", echoDelaySlider_), echoFbAttachment_ (p.getApvts(), "echoFeedback", echoFbSlider_), sampleAttachment_ (std::make_unique<CbAttachment> (p.getApvts(), "sample", sampleSelector_))
{
    // Title
    titleLabel_.setText ("SNES Synth", juce::dontSendNotification);
    titleLabel_.setFont (juce::Font (juce::FontOptions {}.withHeight (22.0f).withStyle ("Bold")));
    titleLabel_.setColour (juce::Label::textColourId, juce::Colour (0xff40ff40));
    titleLabel_.setJustificationType (juce::Justification::centred);
    addAndMakeVisible (titleLabel_);

    // Voice meters — poll processor for envelope levels
    voiceMeters_.setLevelProvider ([&p] (int i) { return p.getVoiceLevel (i); });
    addAndMakeVisible (voiceMeters_);

    // Virtual keyboard — full MIDI range so octave shifting can reach anywhere
    keyboard_.setAvailableRange (0, 127);
    keyboard_.setLowestVisibleKey (currentOctave_ * 12);
    addAndMakeVisible (keyboard_);

    // Octave shift buttons
    auto setupOctBtn = [&] (juce::TextButton& btn, int delta)
    {
        btn.setColour (juce::TextButton::buttonColourId,  juce::Colour (0xff2a2a2a));
        btn.setColour (juce::TextButton::textColourOffId, juce::Colour (0xff40ff40));
        btn.onClick = [this, delta] { shiftOctave (delta); };
        addAndMakeVisible (btn);
    };
    setupOctBtn (octaveDownButton_, -1);
    setupOctBtn (octaveUpButton_,   +1);

    octaveLabel_.setJustificationType (juce::Justification::centred);
    octaveLabel_.setColour (juce::Label::textColourId, juce::Colour (0xff888888));
    octaveLabel_.setFont (juce::Font (juce::FontOptions{}.withHeight (12.0f)));
    octaveLabel_.setText ("C" + juce::String (currentOctave_), juce::dontSendNotification);
    addAndMakeVisible (octaveLabel_);

    // Inspect button
    inspectButton.onClick = [&] {
        if (!inspector)
        {
            inspector = std::make_unique<melatonin::Inspector> (*this);
            inspector->onClose = [this] { inspector.reset(); };
        }
        inspector->setVisible (true);
    };
    addAndMakeVisible (inspectButton);

    // ADSR sliders
    auto setupSlider = [&] (juce::Slider& slider, juce::Label& label, const juce::String& text) {
        slider.setSliderStyle (juce::Slider::RotaryVerticalDrag);
        slider.setTextBoxStyle (juce::Slider::TextBoxBelow, false, 40, 16);
        slider.setColour (juce::Slider::rotarySliderFillColourId, juce::Colour (0xff40ff40));
        slider.setColour (juce::Slider::textBoxTextColourId, juce::Colour (0xff40ff40));
        slider.setColour (juce::Slider::textBoxOutlineColourId, juce::Colours::transparentBlack);
        addAndMakeVisible (slider);

        label.setText (text, juce::dontSendNotification);
        label.setJustificationType (juce::Justification::centred);
        label.setColour (juce::Label::textColourId, juce::Colour (0xff888888));
        label.setFont (juce::Font (juce::FontOptions {}.withHeight (11.0f)));
        addAndMakeVisible (label);
    };

    setupSlider (arSlider_, arLabel_, "AR");
    setupSlider (drSlider_, drLabel_, "DR");
    setupSlider (slSlider_, slLabel_, "SL");
    setupSlider (srSlider_, srLabel_, "SR");

    // Echo knobs
    setupSlider (echoMixSlider_, echoMixLabel_, "Echo Mix");
    setupSlider (echoDelaySlider_, echoDelayLabel_, "Echo Delay");
    setupSlider (echoFbSlider_, echoFbLabel_, "Echo FB");

    // Sample selector ComboBox
    sampleSelector_.addItem ("EP", 1);
    sampleSelector_.addItem ("Organ", 2);
    sampleSelector_.setColour (juce::ComboBox::backgroundColourId, juce::Colour (0xff2a2a2a));
    sampleSelector_.setColour (juce::ComboBox::textColourId, juce::Colour (0xff40ff40));
    sampleSelector_.setColour (juce::ComboBox::outlineColourId, juce::Colour (0xff404040));
    sampleSelector_.setColour (juce::ComboBox::arrowColourId, juce::Colour (0xff888888));
    addAndMakeVisible (sampleSelector_);

    // Load SPC button — opens a file chooser and replaces the sound bank
    loadSpcButton_.setColour (juce::TextButton::buttonColourId, juce::Colour (0xff2a2a2a));
    loadSpcButton_.setColour (juce::TextButton::textColourOffId, juce::Colour (0xff40ff40));
    loadSpcButton_.setColour (juce::ComboBox::outlineColourId, juce::Colour (0xff404040));
    loadSpcButton_.onClick = [this] {
        fileChooser_ = std::make_unique<juce::FileChooser> (
            "Load SPC File", juce::File::getSpecialLocation (juce::File::userHomeDirectory), "*.spc;*.SPC");

        fileChooser_->launchAsync (
            juce::FileBrowserComponent::openMode | juce::FileBrowserComponent::canSelectFiles,
            [this] (const juce::FileChooser& fc) {
                auto results = fc.getResults();
                if (results.isEmpty())
                    return;

                auto error = processorRef.loadFromSpc (results[0]);
                if (error.isNotEmpty())
                {
                    juce::AlertWindow::showMessageBoxAsync (
                        juce::MessageBoxIconType::WarningIcon, "SPC Load Failed", error);
                    return;
                }

                // Detach APVTS binding and repopulate with SPC source names
                sampleAttachment_.reset();
                sampleSelector_.clear (juce::dontSendNotification);
                for (int i = 0; i < processorRef.getSpcSampleCount(); ++i)
                    sampleSelector_.addItem ("Src " + juce::String (i).paddedLeft ('0', 2), i + 1);
                sampleSelector_.setSelectedItemIndex (0, juce::dontSendNotification);
                sampleSelector_.onChange = [this] {
                    processorRef.setSpcSampleIndex (sampleSelector_.getSelectedItemIndex());
                };
            });
    };
    addAndMakeVisible (loadSpcButton_);

    setSize (600, 600);
}

PluginEditor::~PluginEditor() {}

void PluginEditor::shiftOctave (int delta)
{
    currentOctave_ = juce::jlimit (0, 8, currentOctave_ + delta);
    keyboard_.setLowestVisibleKey (currentOctave_ * 12);
    octaveLabel_.setText ("C" + juce::String (currentOctave_), juce::dontSendNotification);
}

void PluginEditor::paint (juce::Graphics& g)
{
    g.fillAll (juce::Colour (0xff1a1a1a));
}

void PluginEditor::resized()
{
    auto area = getLocalBounds().reduced (8);

    // Title row
    auto titleRow = area.removeFromTop (32);
    inspectButton.setBounds (titleRow.removeFromRight (70).reduced (2));
    titleLabel_.setBounds (titleRow);
    area.removeFromTop (4);

    // Sample selector row: [gap] [ComboBox 120px] [gap 6px] [Load SPC button 100px]
    auto selectorRow = area.removeFromTop (28);
    selectorRow.removeFromLeft (8);
    sampleSelector_.setBounds (selectorRow.removeFromLeft (120));
    selectorRow.removeFromLeft (6);
    loadSpcButton_.setBounds (selectorRow.removeFromLeft (100).reduced (0, 2));
    area.removeFromTop (4);

    // Voice meters
    voiceMeters_.setBounds (area.removeFromTop (90));
    area.removeFromTop (8);

    // ADSR knobs
    int labelH = 16;
    {
        auto knobRow = area.removeFromTop (90);
        int knobW = knobRow.getWidth() / 4;
        std::pair<juce::Slider*, juce::Label*> knobPairs[] = {
            { &arSlider_, &arLabel_ },
            { &drSlider_, &drLabel_ },
            { &slSlider_, &slLabel_ },
            { &srSlider_, &srLabel_ }
        };
        for (auto& [slider, label] : knobPairs)
        {
            auto cell = knobRow.removeFromLeft (knobW);
            label->setBounds (cell.removeFromBottom (labelH));
            slider->setBounds (cell);
        }
    }
    area.removeFromTop (8);

    // Echo knobs
    {
        auto echoRow = area.removeFromTop (90);
        int echoW = echoRow.getWidth() / 3;
        std::pair<juce::Slider*, juce::Label*> echoPairs[] = {
            { &echoMixSlider_, &echoMixLabel_ },
            { &echoDelaySlider_, &echoDelayLabel_ },
            { &echoFbSlider_, &echoFbLabel_ }
        };
        for (auto& [slider, label] : echoPairs)
        {
            auto cell = echoRow.removeFromLeft (echoW);
            label->setBounds (cell.removeFromBottom (labelH));
            slider->setBounds (cell);
        }
    }
    area.removeFromTop (8);

    // Octave strip + keyboard at bottom
    auto kbArea = area.removeFromBottom (80 + 22);
    auto octRow = kbArea.removeFromTop (22);
    octaveDownButton_.setBounds (octRow.removeFromLeft (28).reduced (2));
    octaveLabel_.setBounds      (octRow.removeFromLeft (32));
    octaveUpButton_.setBounds   (octRow.removeFromLeft (28).reduced (2));
    keyboard_.setBounds (kbArea);
}
