#pragma once
#include <juce_gui_basics/juce_gui_basics.h>
#include <functional>
#include <array>

class VoiceMeterComponent : public juce::Component, private juce::Timer
{
public:
    VoiceMeterComponent() = default;

    // levelProvider: called on message thread with voice index 0..7, returns 0.0..1.0
    void setLevelProvider (std::function<float(int)> provider)
    {
        levelProvider_ = std::move(provider);
        startTimerHz(30);
    }

    void paint (juce::Graphics& g) override
    {
        auto bounds = getLocalBounds().toFloat();
        g.fillAll (juce::Colour (0xff1a1a1a));

        float laneW = bounds.getWidth() / 8.0f;
        float pad   = laneW * 0.15f;

        for (int i = 0; i < 8; ++i)
        {
            float x      = i * laneW + pad;
            float w      = laneW - pad * 2.0f;
            float filled = levels_[i] * (bounds.getHeight() - 16.0f);

            // Background track
            g.setColour (juce::Colour (0xff2a2a2a));
            g.fillRoundedRectangle (x, 4.0f, w, bounds.getHeight() - 20.0f, 2.0f);

            // Filled bar
            if (filled > 0.0f)
            {
                float barY = bounds.getHeight() - 16.0f - filled + 4.0f;
                g.setColour (juce::Colour (0xff40ff40));
                g.fillRoundedRectangle (x, barY, w, filled, 2.0f);
            }

            // Label
            g.setColour (juce::Colour (0xff888888));
            g.setFont (10.0f);
            g.drawText (juce::String (i + 1),
                        (int)(i * laneW), getHeight() - 16, (int)laneW, 14,
                        juce::Justification::centred);
        }
    }

    void resized() override {}

private:
    void timerCallback() override
    {
        if (!levelProvider_) return;
        bool changed = false;
        for (int i = 0; i < 8; ++i)
        {
            float v = levelProvider_ (i);
            // Smooth decay: fast attack, slower fall
            float target = (v > levels_[i]) ? v : levels_[i] * 0.85f;
            if (std::abs (target - levels_[i]) > 0.001f) { levels_[i] = target; changed = true; }
        }
        if (changed) repaint();
    }

    std::function<float(int)> levelProvider_;
    std::array<float, 8>     levels_ {};

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (VoiceMeterComponent)
};
