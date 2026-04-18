#pragma once
#include <functional>
#include <juce_gui_basics/juce_gui_basics.h>

// Horizontal strip of ADSR preset chips.
// Renders and handles interaction entirely in paint() / mouse callbacks — no
// sub-components — so the chip appearance can be precisely controlled.
class AdsrPresetComponent : public juce::Component
{
public:
    struct Preset
    {
        const char* name;
        int ar, dr, sl, sr;
    };

    static constexpr int kNumPresets = 8;
    static constexpr Preset kPresets[kNumPresets] = {
        { "PAD", 5, 3, 6, 0 }, // slow attack, full sustain hold
        { "PLUCK", 15, 7, 0, 0 }, // instant, fast decay to silence
        { "E.PIANO", 15, 5, 4, 8 }, // instant, medium decay, fading sustain
        { "STRINGS", 8, 3, 6, 0 }, // slow attack, high sustain hold
        { "BASS", 15, 6, 3, 0 }, // punchy attack, mid sustain hold
        { "ORGAN", 15, 0, 7, 0 }, // instant, full sustained hold
        { "CHOIR", 9, 4, 5, 0 }, // medium attack, medium sustain
        { "LEAD", 15, 5, 4, 15 }, // instant, decaying sustain
    };

    // Called on the message thread when the user clicks a preset chip.
    std::function<void (const Preset&)> onPreset;

    AdsrPresetComponent()
    {
        setInterceptsMouseClicks (true, false);
    }

    void paint (juce::Graphics& g) override
    {
        auto bounds = getLocalBounds().toFloat();
        float chipW = bounds.getWidth() / kNumPresets;

        for (int i = 0; i < kNumPresets; ++i)
        {
            auto chip = juce::Rectangle<float> (i * chipW + 1.5f, 1.5f, chipW - 3.0f, bounds.getHeight() - 3.0f);
            const bool active = (i == activeIndex_);
            const bool hovered = (i == hoveredIndex_) && !active;

            // ── Background ───────────────────────────────────────────────
            if (active)
                g.setColour (juce::Colour (0x2a39ff8a)); // phosphor tint
            else if (hovered)
                g.setColour (juce::Colour (0xff1c1c2e));
            else
                g.setColour (juce::Colour (0xff14141f));
            g.fillRoundedRectangle (chip, 3.0f);

            // ── Border ───────────────────────────────────────────────────
            if (active)
                g.setColour (juce::Colour (0xff39ff8a));
            else if (hovered)
                g.setColour (juce::Colour (0xff4a4a6a));
            else
                g.setColour (juce::Colour (0xff2a2a42));
            g.drawRoundedRectangle (chip.reduced (0.5f), 3.0f, 1.0f);

            // ── Label ────────────────────────────────────────────────────
            if (active)
                g.setColour (juce::Colour (0xff39ff8a));
            else if (hovered)
                g.setColour (juce::Colour (0xff8888bb));
            else
                g.setColour (juce::Colour (0xff505072));

            g.setFont (juce::Font (juce::FontOptions {}.withHeight (8.5f).withStyle ("Bold")));
            g.drawText (kPresets[i].name, chip.toNearestInt(), juce::Justification::centred);
        }
    }

    void resized() override {}

    void mouseMove (const juce::MouseEvent& e) override
    {
        int idx = indexAt (e.position.x);
        if (idx != hoveredIndex_)
        {
            hoveredIndex_ = idx;
            repaint();
        }
    }

    void mouseExit (const juce::MouseEvent&) override
    {
        if (hoveredIndex_ != -1)
        {
            hoveredIndex_ = -1;
            repaint();
        }
    }

    void mouseDown (const juce::MouseEvent& e) override
    {
        int idx = indexAt (e.position.x);
        if (idx < 0 || idx >= kNumPresets)
            return;
        activeIndex_ = idx;
        repaint();
        if (onPreset)
            onPreset (kPresets[idx]);
    }

private:
    int indexAt (float x) const noexcept
    {
        if (getWidth() <= 0)
            return -1;
        return juce::jlimit (0, kNumPresets - 1, static_cast<int> (x / (getWidth() / float (kNumPresets))));
    }

    int activeIndex_ = -1;
    int hoveredIndex_ = -1;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (AdsrPresetComponent)
};
