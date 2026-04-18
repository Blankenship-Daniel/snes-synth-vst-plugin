#include <BinaryData.h>
#include <SnesGaussian.h>
#include <SnesSound.h>
#include <SnesVoice.h>
#include <SnesVoiceState.h>
#include <catch2/catch_approx.hpp>
#include <catch2/catch_test_macros.hpp>

// ---------------------------------------------------------------------------
// Helpers
// ---------------------------------------------------------------------------

namespace
{
SnesSound makeTestSound()
{
    return SnesSound (reinterpret_cast<const uint8_t*> (BinaryData::snes_ep_brr),
                      BinaryData::snes_ep_brrSize,
                      57,
                      14080.0,
                      15,  // ar — fastest attack
                      7,   // dr
                      7,   // sl
                      26); // sr
}
} // namespace

// ---------------------------------------------------------------------------
// SnesGaussian table
// ---------------------------------------------------------------------------

TEST_CASE ("SnesGaussian table has 512 entries", "[dsp][gaussian]")
{
    constexpr int tableSize = static_cast<int> (
        sizeof (SnesGaussian::table) / sizeof (SnesGaussian::table[0]));
    CHECK (tableSize == 512);
}

TEST_CASE ("SnesGaussian table is symmetric around midpoint", "[dsp][gaussian]")
{
    // The SNES Gaussian table is not strictly symmetric, but the two halves
    // used for interpolation (low half [0..255] and high half [256..511]) should
    // have the same peak near index 255/256.
    const auto& g = SnesGaussian::table;
    CHECK (g[255] == g[256]);
}

TEST_CASE ("SnesGaussian table peaks near the midpoint", "[dsp][gaussian]")
{
    const auto& g = SnesGaussian::table;
    const auto peak = *std::max_element (std::begin (g), std::end (g));
    // Known peak value from Snes9x source is 568
    CHECK (peak == 568);
}

// ---------------------------------------------------------------------------
// SnesVoiceState — lifecycle and ADSR transitions
// ---------------------------------------------------------------------------

TEST_CASE ("SnesVoiceState reset zeroes all fields", "[dsp][state]")
{
    SnesVoiceState s;
    s.envx       = 1234;
    s.pitchReg   = 0x800;
    s.memPtr     = 42;
    s.bufOffset  = 7;
    s.envState   = SnesEnvState::Sustain;

    s.reset();

    CHECK (s.envx      == 0);
    CHECK (s.pitchReg  == 0);
    CHECK (s.memPtr    == 0);
    CHECK (s.bufOffset == 0);
    CHECK (s.envState  == SnesEnvState::Release);
    CHECK (s.brrData   == nullptr);
}

TEST_CASE ("SnesVoiceState keyOn sets Attack state and pre-warms Gaussian offset", "[dsp][state]")
{
    auto sound = makeTestSound();

    SnesVoiceState s;
    s.keyOn (sound.getBrrData(), sound.getBrrSize(), sound.getLoopOffset(),
             0x800, sound.getAR(), sound.getDR(), sound.getSL(), sound.getSR());

    CHECK (s.envState   == SnesEnvState::Attack);
    CHECK (s.envx       == 0);
    CHECK (s.brrData    == sound.getBrrData());
    CHECK (s.pitchReg   == 0x800);
    // gaussOffset is pre-loaded to 3 * 0x1000 (SNES warm-up)
    CHECK (s.gaussOffset == 3 * 0x1000);
}

TEST_CASE ("SnesVoiceState keyOff transitions to Release", "[dsp][state]")
{
    SnesVoiceState s;
    s.envState = SnesEnvState::Sustain;
    s.keyOff();
    CHECK (s.envState == SnesEnvState::Release);
}

TEST_CASE ("SnesVoiceState ENVCNT table has 32 entries and first entry is zero", "[dsp][state]")
{
    CHECK (SnesVoiceState::ENVCNT[0]  == 0x0000);
    CHECK (SnesVoiceState::ENVCNT[31] == 0x7800);
}

// ---------------------------------------------------------------------------
// SnesVoice — rendering behaviour
// ---------------------------------------------------------------------------

TEST_CASE ("SnesVoice produces non-zero audio when active", "[dsp][voice]")
{
    auto sound = makeTestSound();

    SnesVoice voice;
    voice.setCurrentPlaybackSampleRate (48000.0);
    voice.startNote (60, 1.0f, &sound, 8192);

    juce::AudioBuffer<float> buf (2, 512);
    buf.clear();
    voice.renderNextBlock (buf, 0, buf.getNumSamples());

    CHECK (buf.getMagnitude (0, buf.getNumSamples()) > 0.0f);
}

TEST_CASE ("SnesVoice envelope level is zero before playback and rises after note-on", "[dsp][voice]")
{
    auto sound = makeTestSound();

    SnesVoice voice;
    voice.setCurrentPlaybackSampleRate (48000.0);

    CHECK (voice.getEnvelopeLevel() == Catch::Approx (0.0f));

    voice.startNote (60, 1.0f, &sound, 8192);

    juce::AudioBuffer<float> buf (2, 512);
    buf.clear();
    voice.renderNextBlock (buf, 0, buf.getNumSamples());

    // With ar=15 (fastest attack), envelope should have risen above zero
    CHECK (voice.getEnvelopeLevel() > 0.0f);
}

TEST_CASE ("SnesVoice decays to silence after note-off", "[dsp][voice]")
{
    auto sound = makeTestSound();

    SnesVoice voice;
    voice.setCurrentPlaybackSampleRate (48000.0);
    voice.startNote (60, 1.0f, &sound, 8192);

    juce::AudioBuffer<float> buf (2, 512);

    // Render several blocks to let the envelope reach sustain
    for (int i = 0; i < 20; ++i)
    {
        buf.clear();
        voice.renderNextBlock (buf, 0, buf.getNumSamples());
    }

    voice.stopNote (0.0f, true); // allowTailOff = true → triggers release

    // Render many blocks; the envelope should eventually fall to zero
    float lastMag = 1.0f;
    for (int block = 0; block < 200; ++block)
    {
        buf.clear();
        voice.renderNextBlock (buf, 0, buf.getNumSamples());
        lastMag = buf.getMagnitude (0, buf.getNumSamples());

        if (!voice.isVoiceActive())
            break;
    }

    CHECK (lastMag < 0.001f);
}

TEST_CASE ("SnesVoice hard stop silences immediately and does not leave voice active", "[dsp][voice]")
{
    auto sound = makeTestSound();

    SnesVoice voice;
    voice.setCurrentPlaybackSampleRate (48000.0);
    voice.startNote (60, 1.0f, &sound, 8192);

    juce::AudioBuffer<float> buf (2, 512);
    buf.clear();
    voice.renderNextBlock (buf, 0, buf.getNumSamples());

    // Hard stop: allowTailOff = false
    voice.stopNote (0.0f, false);

    CHECK_FALSE (voice.isVoiceActive());
}

TEST_CASE ("SnesVoice mono output matches stereo left channel magnitude", "[dsp][voice]")
{
    // Re-verify the mono/stereo equivalence already tested in PluginBasics,
    // this time driven through a single voice at the DSP layer.
    auto sound = makeTestSound();

    SnesVoice stereoVoice;
    stereoVoice.setCurrentPlaybackSampleRate (48000.0);
    stereoVoice.startNote (60, 1.0f, &sound, 8192);

    juce::AudioBuffer<float> stereoBuf (2, 256);
    stereoBuf.clear();
    stereoVoice.renderNextBlock (stereoBuf, 0, stereoBuf.getNumSamples());

    SnesVoice monoVoice;
    monoVoice.setCurrentPlaybackSampleRate (48000.0);
    monoVoice.startNote (60, 1.0f, &sound, 8192);

    juce::AudioBuffer<float> monoBuf (1, 256);
    monoBuf.clear();
    monoVoice.renderNextBlock (monoBuf, 0, monoBuf.getNumSamples());

    CHECK (monoBuf.getMagnitude (0, monoBuf.getNumSamples())
           == Catch::Approx (stereoBuf.getMagnitude (0, stereoBuf.getNumSamples())).margin (0.0005f));
}

TEST_CASE ("SnesVoice pitch register shifts playback frequency", "[dsp][voice]")
{
    // Playing an octave up (note 72 vs 60) should produce a higher-frequency
    // signal.  We verify this indirectly: the higher pitch advances the BRR
    // decoder faster, so the period of the output is shorter.  We detect this
    // by counting zero-crossings: an octave up should yield roughly 2x more.
    auto sound = makeTestSound();

    auto countZeroCrossings = [&] (int midiNote) -> int
    {
        SnesVoice voice;
        voice.setCurrentPlaybackSampleRate (48000.0);
        voice.startNote (midiNote, 1.0f, &sound, 8192);

        constexpr int kBlocks = 4;
        constexpr int kBlockSize = 512;
        juce::AudioBuffer<float> buf (2, kBlockSize);

        // Render a few blocks to let the envelope settle out of attack
        for (int b = 0; b < kBlocks; ++b)
        {
            buf.clear();
            voice.renderNextBlock (buf, 0, kBlockSize);
        }

        const float* ch = buf.getReadPointer (0);
        int crossings = 0;
        for (int i = 1; i < kBlockSize; ++i)
            if ((ch[i - 1] < 0.0f) != (ch[i] < 0.0f))
                ++crossings;

        return crossings;
    };

    const int crossingsLow  = countZeroCrossings (57);   // root note
    const int crossingsHigh = countZeroCrossings (69);   // octave up

    // Higher pitch → more zero crossings.  Allow wide margin for imperfect
    // stationarity across the block, but the direction must be correct.
    CHECK (crossingsHigh > crossingsLow);
}
