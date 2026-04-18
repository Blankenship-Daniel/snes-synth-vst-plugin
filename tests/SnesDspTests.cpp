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
// Owns a Synthesiser with a single SnesVoice and SnesSound so that tests
// drive the voice through the Synthesiser contract (which sets currentlyPlayingNote
// and makes isVoiceActive() work correctly).
struct VoiceHarness
{
    juce::Synthesiser synth;
    SnesVoice* voice; // observer ptr — synth owns via OwnedArray

    explicit VoiceHarness (double sampleRate = 48000.0)
    {
        voice = new SnesVoice();
        synth.addVoice (voice);
        synth.addSound (new SnesSound (
            reinterpret_cast<const uint8_t*> (BinaryData::snes_ep_brr),
            BinaryData::snes_ep_brrSize,
            57, 14080.0,
            15, 7, 7, 26)); // ar=15 fastest attack; dr/sl/sr standard
        synth.setCurrentPlaybackSampleRate (sampleRate);
    }

    // Render one block, optionally with a note-on at offset 0.
    juce::AudioBuffer<float> render (int numSamples = 512, int noteOn = -1, int noteOff = -1)
    {
        juce::MidiBuffer midi;
        if (noteOn >= 0)
            midi.addEvent (juce::MidiMessage::noteOn (1, noteOn, static_cast<juce::uint8> (100)), 0);
        if (noteOff >= 0)
            midi.addEvent (juce::MidiMessage::noteOff (1, noteOff), 0);

        juce::AudioBuffer<float> buf (2, numSamples);
        buf.clear();
        synth.renderNextBlock (buf, midi, 0, numSamples);
        return buf;
    }

    void allNotesOff() { synth.allNotesOff (0, false); }
};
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

TEST_CASE ("SnesGaussian table has known boundary values", "[dsp][gaussian]")
{
    // Verify specific values extracted from the authoritative Snes9x table.
    // g[0]=0 and g[511]=500 are the exact first and last entries.
    // The peak (568) lies in the upper half — the table is NOT symmetric.
    const auto& g = SnesGaussian::table;
    CHECK (g[0]   == 0);
    CHECK (g[255] == 351);
    CHECK (g[256] == 354);
    CHECK (g[511] == 500);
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
    SnesSound sound (reinterpret_cast<const uint8_t*> (BinaryData::snes_ep_brr),
                     BinaryData::snes_ep_brrSize, 57, 14080.0, 15, 7, 7, 26);

    SnesVoiceState s;
    s.keyOn (sound.getBrrData(), sound.getBrrSize(), sound.getLoopOffset(),
             0x800, sound.getAR(), sound.getDR(), sound.getSL(), sound.getSR());

    CHECK (s.envState   == SnesEnvState::Attack);
    CHECK (s.envx       == 0);
    CHECK (s.brrData    == sound.getBrrData());
    CHECK (s.pitchReg   == 0x800);
    // gaussOffset is pre-loaded to (3*0x1000 - pitchReg) so that after the
    // first pitchReg increment in the render loop it reaches exactly 3*0x1000,
    // firing 3 BRR warm-up decodes before the first output sample.
    CHECK (s.gaussOffset == 3 * 0x1000 - 0x800);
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
    VoiceHarness h;
    auto buf = h.render (512, 60);
    CHECK (buf.getMagnitude (0, buf.getNumSamples()) > 0.0f);
}

TEST_CASE ("SnesVoice envelope level is zero before playback and rises after note-on", "[dsp][voice]")
{
    VoiceHarness h;
    CHECK (h.voice->getEnvelopeLevel() == Catch::Approx (0.0f));

    h.render (512, 60); // note-on triggers during this block

    // With ar=15 (fastest attack), envelope should have risen above zero
    CHECK (h.voice->getEnvelopeLevel() > 0.0f);
}

TEST_CASE ("SnesVoice decays to silence after note-off", "[dsp][voice]")
{
    VoiceHarness h;

    // Let envelope reach sustain
    h.render (512, 60);
    for (int i = 0; i < 19; ++i)
        h.render (512);

    // Note-off — triggers Release phase
    h.render (512, -1, 60);

    // Render until voice becomes inactive or we exceed budget
    float lastMag = 1.0f;
    for (int block = 0; block < 200; ++block)
    {
        auto buf = h.render (512);
        lastMag = buf.getMagnitude (0, buf.getNumSamples());
        if (!h.voice->isVoiceActive())
            break;
    }

    CHECK (lastMag < 0.001f);
}

TEST_CASE ("SnesVoice hard stop silences immediately and does not leave voice active", "[dsp][voice]")
{
    VoiceHarness h;
    h.render (512, 60); // note-on

    h.allNotesOff(); // allowTailOff=false → immediate stop

    CHECK_FALSE (h.voice->isVoiceActive());
}

TEST_CASE ("SnesVoice mono output matches stereo left channel magnitude", "[dsp][voice]")
{
    // Re-verify the mono/stereo equivalence: if renderNextBlock doubled the signal
    // into the single mono channel, the mono magnitude would be ~2x higher.
    juce::MidiBuffer noteOn;
    noteOn.addEvent (juce::MidiMessage::noteOn (1, 60, static_cast<juce::uint8> (100)), 0);

    // Stereo synth
    juce::Synthesiser stereoSynth;
    stereoSynth.setCurrentPlaybackSampleRate (48000.0);
    stereoSynth.addVoice (new SnesVoice());
    stereoSynth.addSound (new SnesSound (
        reinterpret_cast<const uint8_t*> (BinaryData::snes_ep_brr),
        BinaryData::snes_ep_brrSize, 57, 14080.0, 15, 7, 7, 26));

    juce::AudioBuffer<float> stereoBuf (2, 256);
    stereoBuf.clear();
    stereoSynth.renderNextBlock (stereoBuf, noteOn, 0, 256);

    // Mono synth
    juce::Synthesiser monoSynth;
    monoSynth.setCurrentPlaybackSampleRate (48000.0);
    monoSynth.addVoice (new SnesVoice());
    monoSynth.addSound (new SnesSound (
        reinterpret_cast<const uint8_t*> (BinaryData::snes_ep_brr),
        BinaryData::snes_ep_brrSize, 57, 14080.0, 15, 7, 7, 26));

    juce::AudioBuffer<float> monoBuf (1, 256);
    monoBuf.clear();
    monoSynth.renderNextBlock (monoBuf, noteOn, 0, 256);

    CHECK (monoBuf.getMagnitude (0, monoBuf.getNumSamples())
           == Catch::Approx (stereoBuf.getMagnitude (0, stereoBuf.getNumSamples())).margin (0.0005f));
}

TEST_CASE ("SnesVoice pitch register shifts playback frequency", "[dsp][voice]")
{
    // Playing a higher note should produce more zero-crossings per block
    // (shorter period = higher frequency).
    auto countZeroCrossings = [] (int midiNote) -> int
    {
        VoiceHarness h;

        // Fire note-on and render several blocks to let the envelope settle
        h.render (512, midiNote);
        for (int b = 1; b < 4; ++b)
            h.render (512);

        auto buf = h.render (512); // sample this block
        const float* ch = buf.getReadPointer (0);
        int crossings = 0;
        for (int i = 1; i < 512; ++i)
            if ((ch[i - 1] < 0.0f) != (ch[i] < 0.0f))
                ++crossings;
        return crossings;
    };

    const int crossingsLow  = countZeroCrossings (57); // root note (A3)
    const int crossingsHigh = countZeroCrossings (69); // octave up (A4)

    // Higher pitch → more zero crossings.
    CHECK (crossingsHigh > crossingsLow);
}
