#pragma once
#include <juce_audio_processors/juce_audio_processors.h>
#include <juce_gui_basics/juce_gui_basics.h>

// Live ADSR envelope curve visualizer.
// Polls the APVTS at 30 Hz and redraws a stylised exponential curve
// that updates as the Attack / Decay / Sustain / Release knobs are turned.
class AdsrCurveComponent : public juce::Component, private juce::Timer
{
public:
    AdsrCurveComponent() = default;

    void setApvts (juce::AudioProcessorValueTreeState* apvts)
    {
        apvts_ = apvts;
        startTimerHz (30);
    }

    void paint (juce::Graphics& g) override
    {
        auto allBounds = getLocalBounds().toFloat();

        // Panel background + border
        g.setColour (juce::Colour (0xff14141f));
        g.fillRoundedRectangle (allBounds, 3.0f);
        g.setColour (juce::Colour (0xff3a3a5c));
        g.drawRoundedRectangle (allBounds.reduced (0.5f), 3.0f, 1.0f);

        if (apvts_ == nullptr)
            return;

        // Read current parameter values (safe to call from message thread)
        const int ar = static_cast<int> (*apvts_->getRawParameterValue ("ar")); // 0-15
        const int dr = static_cast<int> (*apvts_->getRawParameterValue ("dr")); // 0-7
        const int sl = static_cast<int> (*apvts_->getRawParameterValue ("sl")); // 0-7
        const int sr = static_cast<int> (*apvts_->getRawParameterValue ("sr")); // 0-31

        // Reserve bottom strip for A/D/S/R phase labels
        auto labelStrip = allBounds.removeFromBottom (10.0f);
        auto curveArea = allBounds.reduced (5.0f, 5.0f);

        // ── Segment widths ────────────────────────────────────────────────
        // Higher parameter value = faster phase = narrower segment.
        // Widths are proportional fractions; normalised to curveArea.getWidth().
        float aw = juce::jmap (static_cast<float> (ar), 0.0f, 15.0f, 0.30f, 0.05f);
        float dw = juce::jmap (static_cast<float> (dr), 0.0f, 7.0f, 0.25f, 0.05f);
        float sw = 0.20f; // sustain shown at fixed width
        float rw = juce::jmap (static_cast<float> (sr), 0.0f, 31.0f, 0.25f, 0.04f);
        float totalW = aw + dw + sw + rw;
        float scale = curveArea.getWidth() / totalW;

        // Sustain level: SL 0..7 → visual range 10%..90%
        const float sustainFrac = juce::jmap (static_cast<float> (sl), 0.0f, 7.0f, 0.12f, 0.90f);

        // Key x positions across curveArea
        const float cx = curveArea.getX();
        const float x0 = cx;
        const float x1 = cx + aw * scale; // end of attack
        const float x2 = x1 + dw * scale; // end of decay
        const float x3 = x2 + sw * scale; // end of sustain
        const float x4 = x3 + rw * scale; // end of release

        // Y positions (top = peak, bottom = silence)
        const float yBot = curveArea.getBottom();
        const float yTop = curveArea.getY();
        const float ySus = yBot - sustainFrac * curveArea.getHeight();

        // ── Filled area under the curve ───────────────────────────────────
        juce::Path filled;
        filled.startNewSubPath (x0, yBot);
        filled.lineTo (x1, yTop); // attack — linear rise
        filled.quadraticTo (x1, ySus, x2, ySus); // decay  — exponential approx
        filled.lineTo (x3, ySus); // sustain hold
        filled.lineTo (x4, yBot); // release — linear fall
        filled.closeSubPath();

        g.setColour (juce::Colour (0x2239ff8a)); // phosphor at ~13% alpha
        g.fillPath (filled);

        // ── Stroke ────────────────────────────────────────────────────────
        juce::Path stroke;
        stroke.startNewSubPath (x0, yBot);
        stroke.lineTo (x1, yTop);
        stroke.quadraticTo (x1, ySus, x2, ySus);
        stroke.lineTo (x3, ySus);
        stroke.lineTo (x4, yBot);

        g.setColour (juce::Colour (0xff39ff8a)); // phosphor green
        g.strokePath (stroke, juce::PathStrokeType (1.5f, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));

        // ── Phase labels ──────────────────────────────────────────────────
        g.setFont (juce::Font (juce::FontOptions {}.withHeight (7.0f)));
        g.setColour (juce::Colour (0xff4a4a6a));
        const struct
        {
            const char* name;
            float xa, xb;
        } segments[] = {
            { "A", x0, x1 }, { "D", x1, x2 }, { "S", x2, x3 }, { "R", x3, x4 }
        };
        for (auto& seg : segments)
        {
            int lx = static_cast<int> (seg.xa);
            int lw = static_cast<int> (seg.xb - seg.xa);
            int ly = static_cast<int> (labelStrip.getY());
            g.drawText (seg.name, lx, ly, lw, 9, juce::Justification::centred);
        }
    }

    void resized() override {}

private:
    void timerCallback() override { repaint(); }

    juce::AudioProcessorValueTreeState* apvts_ = nullptr;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (AdsrCurveComponent)
};
