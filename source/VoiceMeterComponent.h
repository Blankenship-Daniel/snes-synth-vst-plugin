#pragma once
#include "SnesVoiceState.h"
#include <array>
#include <functional>
#include <juce_gui_basics/juce_gui_basics.h>

// VoiceMeterComponent — 8-lane SNES voice activity display.
//
// Each lane shows (top → bottom):
//   Phase dot  : colour indicates ADSR state (green=Attack, yellow=Decay,
//                blue=Sustain, grey=Release/inactive)
//   Level bar  : envelope amplitude 0–1, with soft glow bloom; decays at 0.85×/tick
//   Note name  : MIDI note as e.g. "C4", or "–" when inactive
//   Lane number: 1–8 in dim text at the bottom
//
// Polling: timerCallback() fires at 30 Hz (started by setLevelProvider()).
// All three providers are called on the message thread; they read atomics written
// by SnesVoice on the audio thread — no locks needed.
class VoiceMeterComponent : public juce::Component, private juce::Timer
{
public:
    VoiceMeterComponent() = default;

    // levelProvider: called on message thread with voice index 0..7, returns 0.0..1.0
    void setLevelProvider (std::function<float (int)> provider)
    {
        levelProvider_ = std::move (provider);
        startTimerHz (30);
    }

    void setPhaseProvider (std::function<SnesEnvState (int)> provider)
    {
        phaseProvider_ = std::move (provider);
    }

    void setNoteProvider (std::function<int (int)> provider)
    {
        noteProvider_ = std::move (provider);
    }

    void paint (juce::Graphics& g) override
    {
        auto bounds = getLocalBounds().toFloat();
        g.fillAll (juce::Colour (0xff14141f));

        float laneW = bounds.getWidth() / 8.0f;
        float pad = laneW * 0.15f;

        for (int i = 0; i < 8; ++i)
        {
            float x = i * laneW + pad;
            float w = laneW - pad * 2.0f;

            // Phase dot at top of lane
            SnesEnvState phase = phaseProvider_ ? phaseProvider_ (i) : SnesEnvState::Release;
            float level = levels_[i];
            bool active = level > 0.005f;

            juce::Colour phaseColor;
            if (!active)
                phaseColor = juce::Colour (0xff2a2a40);
            else
            {
                switch (phase)
                {
                    case SnesEnvState::Attack:
                        phaseColor = juce::Colour (0xff39ff8a);
                        break;
                    case SnesEnvState::Decay:
                        phaseColor = juce::Colour (0xffc0a000);
                        break;
                    case SnesEnvState::Sustain:
                        phaseColor = juce::Colour (0xff5090e0);
                        break;
                    case SnesEnvState::Release:
                        phaseColor = juce::Colour (0xff606080);
                        break;
                }
            }

            // Phase dot (9×9 px — large enough to read phase state at a glance)
            float dotCx = x + w * 0.5f;
            g.setColour (phaseColor);
            g.fillEllipse (dotCx - 4.5f, 1.5f, 9.0f, 9.0f);

            // Bar track
            float trackTop = 13.0f;
            float trackH = bounds.getHeight() - 31.0f;
            g.setColour (juce::Colour (0xff1e1e30));
            g.fillRoundedRectangle (x, trackTop, w, trackH, 2.0f);

            // Filled bar with soft glow bloom
            if (level > 0.0f)
            {
                float filled = level * trackH;
                float barY = trackTop + trackH - filled;

                juce::Colour barColor = phaseColor.withAlpha (0.90f);

                // Wider, dim glow layer behind the bar
                g.setColour (barColor.withAlpha (0.22f));
                g.fillRoundedRectangle (x - 1.5f, barY, w + 3.0f, filled, 3.0f);

                // Crisp filled bar
                g.setColour (barColor);
                g.fillRoundedRectangle (x, barY, w, filled, 2.0f);
            }

            // Note name
            juce::String noteName;
            if (active && noteProvider_)
            {
                int midiNote = noteProvider_ (i);
                if (midiNote >= 0)
                {
                    const char* noteNames[] = { "C", "C#", "D", "D#", "E", "F", "F#", "G", "G#", "A", "A#", "B" };
                    noteName = juce::String (noteNames[midiNote % 12])
                               + juce::String (midiNote / 12 - 1);
                }
            }

            g.setFont (juce::Font (juce::FontOptions {}.withHeight (8.0f)));
            g.setColour (active ? phaseColor.withAlpha (0.9f) : juce::Colour (0xff3a3a5c));
            g.drawText (noteName.isEmpty() ? "-" : noteName,
                (int) (i * laneW),
                (int) (bounds.getHeight() - 16),
                (int) laneW,
                10,
                juce::Justification::centred,
                false);

            // Voice number
            g.setColour (juce::Colour (0xff4a4a6a));
            g.setFont (juce::Font (juce::FontOptions {}.withHeight (7.0f)));
            g.drawText (juce::String (i + 1),
                (int) (i * laneW),
                (int) (bounds.getHeight() - 7),
                (int) laneW,
                7,
                juce::Justification::centred,
                false);
        }
    }

    void resized() override {}

private:
    void timerCallback() override
    {
        if (!levelProvider_)
            return;
        bool changed = false;
        for (int i = 0; i < 8; ++i)
        {
            float v = levelProvider_ (i);
            float target = (v > levels_[i]) ? v : levels_[i] * 0.85f;
            if (std::abs (target - levels_[i]) > 0.001f)
            {
                levels_[i] = target;
                changed = true;
            }
        }
        if (changed)
            repaint();
    }

    std::function<float (int)> levelProvider_;
    std::function<SnesEnvState (int)> phaseProvider_;
    std::function<int (int)> noteProvider_;
    std::array<float, 8> levels_ {};

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (VoiceMeterComponent)
};
