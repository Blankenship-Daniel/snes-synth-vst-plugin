#include "PluginEditor.h"

PluginEditor::PluginEditor (PluginProcessor& p)
    : AudioProcessorEditor (&p),
      processorRef (p),
      keyboard_ (p.getKeyboardState(), juce::MidiKeyboardComponent::horizontalKeyboard),
      arAttachment_ (p.getApvts(), "ar", arSlider_),
      drAttachment_ (p.getApvts(), "dr", drSlider_),
      slAttachment_ (p.getApvts(), "sl", slSlider_),
      srAttachment_ (p.getApvts(), "sr", srSlider_),
      echoMixAttachment_ (p.getApvts(), "echoMix", echoMixSlider_),
      echoDelayAttachment_ (p.getApvts(), "echoDelay", echoDelaySlider_),
      echoFbAttachment_ (p.getApvts(), "echoFeedback", echoFbSlider_),
      sampleAttachment_ (std::make_unique<CbAttachment> (p.getApvts(), "sample", sampleSelector_))
{
    // ── Title labels ────────────────────────────────────────────────────────
    titleLabel_.setText ("SNES Synth", juce::dontSendNotification);
    titleLabel_.setFont (juce::Font (juce::FontOptions {}.withHeight (20.0f).withStyle ("Bold")));
    titleLabel_.setColour (juce::Label::textColourId, juce::Colour (kPhosphor));
    titleLabel_.setJustificationType (juce::Justification::centredLeft);
    addAndMakeVisible (titleLabel_);

    chipLabel_.setText (juce::String::fromUTF8 ("S-DSP \xc2\xb7 SPC700"), juce::dontSendNotification);
    chipLabel_.setFont (juce::Font (juce::FontOptions {}.withHeight (10.0f)));
    chipLabel_.setColour (juce::Label::textColourId, juce::Colour (kTextDim));
    chipLabel_.setJustificationType (juce::Justification::centredRight);
    addAndMakeVisible (chipLabel_);

    // ── ADSR curve — polls APVTS at 30 Hz, redraws live shape ───────────────
    adsrCurve_.setApvts (&p.getApvts());
    addAndMakeVisible (adsrCurve_);

    // ── Preset strip — chip buttons that load ADSR values into APVTS ─────────
    presetStrip_.onPreset = [this] (const AdsrPresetComponent::Preset& preset) {
        auto& apvts = processorRef.getApvts();
        auto set = [&apvts] (const juce::String& id, float v) {
            if (auto* rp = dynamic_cast<juce::RangedAudioParameter*> (apvts.getParameter (id)))
                rp->setValueNotifyingHost (rp->getNormalisableRange().convertTo0to1 (v));
        };
        set ("ar", float (preset.ar));
        set ("dr", float (preset.dr));
        set ("sl", float (preset.sl));
        set ("sr", float (preset.sr));
    };
    addAndMakeVisible (presetStrip_);

    // ── Voice meters — level + phase + note from processor ──────────────────
    voiceMeters_.setLevelProvider ([&p] (int i) { return p.getVoiceLevel (i); });
    voiceMeters_.setPhaseProvider ([&p] (int i) { return p.getVoicePhase (i); });
    voiceMeters_.setNoteProvider ([&p] (int i) { return p.getVoiceNote (i); });
    addAndMakeVisible (voiceMeters_);

    // ── Virtual keyboard ────────────────────────────────────────────────────
    keyboard_.setAvailableRange (0, 127);
    keyboard_.setLowestVisibleKey (currentOctave_ * 12);
    addAndMakeVisible (keyboard_);

    // ── Octave shift buttons ────────────────────────────────────────────────
    auto setupOctBtn = [&] (juce::TextButton& btn, int delta) {
        btn.setColour (juce::TextButton::buttonColourId, juce::Colour (kBgPanel));
        btn.setColour (juce::TextButton::textColourOffId, juce::Colour (kTextMid));
        btn.onClick = [this, delta] { shiftOctave (delta); };
        addAndMakeVisible (btn);
    };
    setupOctBtn (octaveDownButton_, -1);
    setupOctBtn (octaveUpButton_, +1);

    octaveLabel_.setJustificationType (juce::Justification::centred);
    octaveLabel_.setColour (juce::Label::textColourId, juce::Colour (kTextHi));
    octaveLabel_.setFont (juce::Font (juce::FontOptions {}.withHeight (12.0f)));
    octaveLabel_.setText ("C" + juce::String (currentOctave_), juce::dontSendNotification);
    addAndMakeVisible (octaveLabel_);

#if JUCE_DEBUG
    // ── Inspect button (debug builds only) ──────────────────────────────────
    inspectButton.onClick = [&] {
        if (!inspector)
        {
            inspector = std::make_unique<melatonin::Inspector> (*this);
            inspector->onClose = [this] { inspector.reset(); };
        }
        inspector->setVisible (true);
    };
    addAndMakeVisible (inspectButton);
#endif

    // ── Knob factory — style + SNES button fill colour ──────────────────────
    // SNES controller button mapping: Y=yellow(Attack), B=purple(Decay),
    //                                 X=blue(Sustain),  A=red(Release)
    auto setupSlider = [&] (juce::Slider& slider, juce::Label& label, const juce::String& text, juce::Colour fill) {
        slider.setSliderStyle (juce::Slider::RotaryVerticalDrag);
        slider.setTextBoxStyle (juce::Slider::TextBoxBelow, false, 52, 16);
        slider.setColour (juce::Slider::rotarySliderFillColourId, fill);
        slider.setColour (juce::Slider::thumbColourId, juce::Colour (0xff6090dd));
        slider.setColour (juce::Slider::rotarySliderOutlineColourId, juce::Colour (kBgInset));
        slider.setColour (juce::Slider::textBoxTextColourId, fill.brighter (0.15f));
        slider.setColour (juce::Slider::textBoxOutlineColourId, juce::Colours::transparentBlack);
        slider.setColour (juce::Slider::textBoxBackgroundColourId, juce::Colours::transparentBlack);
        addAndMakeVisible (slider);

        label.setText (text, juce::dontSendNotification);
        label.setJustificationType (juce::Justification::centred);
        label.setColour (juce::Label::textColourId, juce::Colour (kTextMid));
        label.setFont (juce::Font (juce::FontOptions {}.withHeight (10.0f)));
        addAndMakeVisible (label);
    };

    setupSlider (arSlider_, arLabel_, "Attack", juce::Colour (kSnesY));
    setupSlider (drSlider_, drLabel_, "Decay", juce::Colour (kSnesB));
    setupSlider (slSlider_, slLabel_, "Sustain", juce::Colour (kSnesX));
    setupSlider (srSlider_, srLabel_, "Release", juce::Colour (kSnesA));

    juce::Colour echoFill (0xff4888c0);
    setupSlider (echoMixSlider_, echoMixLabel_, "Mix", echoFill);
    setupSlider (echoDelaySlider_, echoDelayLabel_, "Delay", echoFill);
    setupSlider (echoFbSlider_, echoFbLabel_, "Feedback", echoFill);

    // Echo delay is in milliseconds — show units, no decimal places
    echoDelaySlider_.setTextValueSuffix (" ms");
    echoDelaySlider_.setNumDecimalPlacesToDisplay (0);

    // ── Sample selector ──────────────────────────────────────────────────────
    sampleSelector_.addItem ("EP", 1);
    sampleSelector_.addItem ("Organ", 2);
    sampleSelector_.setColour (juce::ComboBox::backgroundColourId, juce::Colour (kBgInset));
    sampleSelector_.setColour (juce::ComboBox::textColourId, juce::Colour (kPhosphor));
    sampleSelector_.setColour (juce::ComboBox::outlineColourId, juce::Colour (kBorder));
    sampleSelector_.setColour (juce::ComboBox::arrowColourId, juce::Colour (kTextDim));
    addAndMakeVisible (sampleSelector_);

    // ── Load SPC button ──────────────────────────────────────────────────────
    loadSpcButton_.setColour (juce::TextButton::buttonColourId, juce::Colour (kBgInset));
    loadSpcButton_.setColour (juce::TextButton::textColourOffId, juce::Colour (kPhosphor));
    loadSpcButton_.onClick = [this] {
        fileChooser_ = std::make_unique<juce::FileChooser> (
            "Load SPC File",
            juce::File::getSpecialLocation (juce::File::userHomeDirectory),
            "*.spc;*.SPC");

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

    setSize (580, 560);
}

PluginEditor::~PluginEditor() {}

void PluginEditor::shiftOctave (int delta)
{
    currentOctave_ = juce::jlimit (0, 8, currentOctave_ + delta);
    keyboard_.setLowestVisibleKey (currentOctave_ * 12);
    octaveLabel_.setText ("C" + juce::String (currentOctave_), juce::dontSendNotification);
}

// ── Section panel helper ─────────────────────────────────────────────────────
void PluginEditor::drawSection (juce::Graphics& g, juce::Rectangle<int> bounds, const juce::String& title, juce::Colour accent) const
{
    // Panel fill
    g.setColour (juce::Colour (kBgPanel));
    g.fillRoundedRectangle (bounds.toFloat(), 3.0f);

    // Outer border
    g.setColour (juce::Colour (kBorder));
    g.drawRoundedRectangle (bounds.toFloat().reduced (0.5f), 3.0f, 1.0f);

    // Header stripe
    auto header = bounds.removeFromTop (18);
    g.setColour (juce::Colour (kBgInset));
    g.fillRect (header);

    // Header / body divider
    g.setColour (juce::Colour (kBorder));
    g.drawLine (static_cast<float> (header.getX() + 3), static_cast<float> (header.getBottom()), static_cast<float> (header.getRight() - 3), static_cast<float> (header.getBottom()), 1.0f);

    // Accent dot
    g.setColour (accent);
    g.fillRoundedRectangle (static_cast<float> (header.getX()) + 9.0f,
        static_cast<float> (header.getY()) + 7.0f,
        4.0f,
        4.0f,
        1.0f);

    // Title text
    g.setFont (juce::Font (juce::FontOptions {}.withHeight (8.5f).withStyle ("Bold")));
    g.setColour (juce::Colour (kTextMid));
    g.drawText (title,
        header.withLeft (header.getX() + 20).withRight (header.getRight() - 6),
        juce::Justification::centredLeft);
}

// ── paint ────────────────────────────────────────────────────────────────────
void PluginEditor::paint (juce::Graphics& g)
{
    // Navy chassis base
    g.fillAll (juce::Colour (kBgChassis));

    // Scanline overlay — thin dark lines every 4px for CRT texture
    g.setColour (juce::Colour (0x0c000000));
    for (int y = 0; y < getHeight(); y += 4)
        g.fillRect (0, y, getWidth(), 2);

    // Title bar inset strip
    g.setColour (juce::Colour (kBgInset));
    g.fillRect (0, 0, getWidth(), 44);
    g.setColour (juce::Colour (kBorder));
    g.drawLine (0.0f, 44.0f, static_cast<float> (getWidth()), 44.0f, 1.0f);

    // Section panels (bounds set by resized())
    if (!voiceSectionBounds_.isEmpty())
        drawSection (g, voiceSectionBounds_, "8 VOICES", juce::Colour (kPhosphor));
    if (!adsrSectionBounds_.isEmpty())
        drawSection (g, adsrSectionBounds_, "ADSR ENVELOPE", juce::Colour (kSnesY));
    if (!echoSectionBounds_.isEmpty())
        drawSection (g, echoSectionBounds_, "ECHO / FIR REVERB", juce::Colour (kSnesX));
}

// ── resized ──────────────────────────────────────────────────────────────────
void PluginEditor::resized()
{
    auto area = getLocalBounds().reduced (8);

    // ── Title row (32px) ──────────────────────────────────────────────────
    auto titleRow = area.removeFromTop (32);
#if JUCE_DEBUG
    inspectButton.setBounds (titleRow.removeFromRight (70).reduced (2));
#endif
    chipLabel_.setBounds (titleRow.removeFromRight (120));
    titleLabel_.setBounds (titleRow);
    area.removeFromTop (4);

    // ── Sample selector row (28px) ────────────────────────────────────────
    auto selectorRow = area.removeFromTop (28);
    selectorRow.removeFromLeft (2);
    sampleSelector_.setBounds (selectorRow.removeFromLeft (130));
    selectorRow.removeFromLeft (6);
    loadSpcButton_.setBounds (selectorRow.removeFromLeft (100).reduced (0, 2));
    area.removeFromTop (6);

    // ── Voice section: 18px header + 90px content ────────────────────────
    voiceSectionBounds_ = area.removeFromTop (108);
    voiceMeters_.setBounds (voiceSectionBounds_.withTrimmedTop (18).reduced (6, 4));
    area.removeFromTop (6);

    // ── Preset strip (26px) — chip buttons between voice meters and ADSR ──
    presetStrip_.setBounds (area.removeFromTop (26).reduced (2, 0));
    area.removeFromTop (4);

    // ── ADSR section: 18px header + 88px content (curve panel on the right) ─
    adsrSectionBounds_ = area.removeFromTop (106);
    {
        auto content = adsrSectionBounds_.withTrimmedTop (18).reduced (6, 4);
        int labelH = 14;

        // Live envelope curve — rightmost 96px of the content area
        auto curveCell = content.removeFromRight (96);
        adsrCurve_.setBounds (curveCell.reduced (2));

        // 4 knobs share the remaining width
        int knobW = content.getWidth() / 4;
        std::pair<juce::Slider*, juce::Label*> pairs[] = {
            { &arSlider_, &arLabel_ },
            { &drSlider_, &drLabel_ },
            { &slSlider_, &slLabel_ },
            { &srSlider_, &srLabel_ }
        };
        for (auto& [slider, label] : pairs)
        {
            auto cell = content.removeFromLeft (knobW);
            label->setBounds (cell.removeFromBottom (labelH));
            slider->setBounds (cell);
        }
    }
    area.removeFromTop (6);

    // ── Echo section: 18px header + 88px content ─────────────────────────
    echoSectionBounds_ = area.removeFromTop (106);
    {
        auto content = echoSectionBounds_.withTrimmedTop (18).reduced (6, 4);
        int labelH = 14;
        int knobW = content.getWidth() / 3;
        std::pair<juce::Slider*, juce::Label*> pairs[] = {
            { &echoMixSlider_, &echoMixLabel_ },
            { &echoDelaySlider_, &echoDelayLabel_ },
            { &echoFbSlider_, &echoFbLabel_ }
        };
        for (auto& [slider, label] : pairs)
        {
            auto cell = content.removeFromLeft (knobW);
            label->setBounds (cell.removeFromBottom (labelH));
            slider->setBounds (cell);
        }
    }
    area.removeFromTop (6);

    // ── Keyboard area: remaining space ────────────────────────────────────
    auto octRow = area.removeFromTop (22);
    octaveDownButton_.setBounds (octRow.removeFromLeft (28).reduced (2));
    octaveLabel_.setBounds (octRow.removeFromLeft (36));
    octaveUpButton_.setBounds (octRow.removeFromLeft (28).reduced (2));
    keyboard_.setBounds (area);
}
