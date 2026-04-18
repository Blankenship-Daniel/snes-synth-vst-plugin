#include "helpers/test_helpers.h"

#include <BinaryData.h>
#include <PluginProcessor.h>
#include <SnesSound.h>
#include <SnesVoice.h>
#include <SnesVoiceState.h>
#include <SpcLoader.h>
#include <catch2/catch_approx.hpp>
#include <catch2/catch_test_macros.hpp>
#include <catch2/matchers/catch_matchers_string.hpp>

namespace
{
juce::AudioBuffer<float> renderAudioBlock (PluginProcessor& plugin,
                                           juce::MidiBuffer midiMessages,
                                           int sampleCount = 512)
{
    juce::AudioBuffer<float> buffer (2, sampleCount);
    buffer.clear();

    plugin.processBlock (buffer, midiMessages);

    return buffer;
}

float renderBlock (PluginProcessor& plugin, juce::MidiBuffer midiMessages, int sampleCount = 512)
{
    auto buffer = renderAudioBlock (plugin, midiMessages, sampleCount);
    return buffer.getMagnitude (0, sampleCount);
}

} // namespace

TEST_CASE ("Plugin instance", "[instance]")
{
    PluginProcessor testPlugin;

    SECTION ("name")
    {
        CHECK_THAT (testPlugin.getName().toStdString(),
                    Catch::Matchers::Equals ("SNES Synth"));
    }
}

TEST_CASE ("Plugin renders audio for MIDI note-on", "[audio]")
{
    PluginProcessor plugin;
    plugin.prepareToPlay (48000.0, 512);

    juce::MidiBuffer midiMessages;
    midiMessages.addEvent (juce::MidiMessage::noteOn (1, 60, static_cast<juce::uint8> (100)), 0);

    CHECK (renderBlock (plugin, midiMessages) > 0.001f);
}

TEST_CASE ("Plugin releases note tails after note-off", "[audio]")
{
    PluginProcessor plugin;
    plugin.prepareToPlay (48000.0, 512);

    juce::MidiBuffer noteOn;
    noteOn.addEvent (juce::MidiMessage::noteOn (1, 60, static_cast<juce::uint8> (100)), 0);
    juce::MidiBuffer emptyMidi;

    CHECK (renderBlock (plugin, noteOn) > 0.001f);
    CHECK (renderBlock (plugin, emptyMidi) > 0.001f);

    juce::MidiBuffer noteOff;
    noteOff.addEvent (juce::MidiMessage::noteOff (1, 60), 0);

    CHECK (renderBlock (plugin, noteOff) > 0.0f);

    float tailMagnitude = 0.0f;

    for (int blockIndex = 0; blockIndex < 32; ++blockIndex)
        tailMagnitude = renderBlock (plugin, emptyMidi);

    CHECK (tailMagnitude < 0.0005f);
}

TEST_CASE ("Plugin clears active voices on playback restart", "[audio]")
{
    PluginProcessor plugin;
    plugin.prepareToPlay (48000.0, 512);

    juce::MidiBuffer noteOn;
    noteOn.addEvent (juce::MidiMessage::noteOn (1, 60, static_cast<juce::uint8> (100)), 0);
    juce::MidiBuffer emptyMidi;

    CHECK (renderBlock (plugin, noteOn) > 0.001f);

    plugin.releaseResources();
    plugin.prepareToPlay (48000.0, 512);

    CHECK (renderBlock (plugin, emptyMidi) < 0.0001f);
}

TEST_CASE ("Plugin editor can be created", "[editor]")
{
    runWithinPluginEditor ([&] (PluginProcessor& plugin) {
        REQUIRE (plugin.getActiveEditor() != nullptr);
    });
}

TEST_CASE ("SnesVoice envelope level rises on note-on and resets on hard stop", "[voice]")
{
    juce::Synthesiser synth;
    synth.setCurrentPlaybackSampleRate (48000.0);
    auto* voice = new SnesVoice();
    synth.addVoice (voice); // synth takes ownership; keep observer ptr
    synth.addSound (new SnesSound (
        reinterpret_cast<const uint8_t*> (BinaryData::snes_ep_brr),
        BinaryData::snes_ep_brrSize, 57, 14080.0, 15, 0, 0, 26));

    CHECK (voice->getEnvelopeLevel() == Catch::Approx (0.0f));

    juce::MidiBuffer noteOn;
    noteOn.addEvent (juce::MidiMessage::noteOn (1, 60, static_cast<juce::uint8> (100)), 0);

    juce::AudioBuffer<float> buf (2, 512);
    buf.clear();
    synth.renderNextBlock (buf, noteOn, 0, buf.getNumSamples());

    // ar=15 is the fastest attack — level should have risen after one block
    CHECK (voice->getEnvelopeLevel() > 0.0f);

    // Hard stop must clear the envelope immediately
    synth.allNotesOff (0, false); // allowTailOff=false → immediate reset
    CHECK (voice->getEnvelopeLevel() == Catch::Approx (0.0f));
}

TEST_CASE ("SnesVoice does not double mono output", "[voice]")
{
    // Two identical synths — one outputs stereo, one outputs mono.
    // Channel-0 magnitude must match; if renderNextBlock doubled the signal
    // into the single mono channel, the mono magnitude would be ~2x higher.
    juce::MidiBuffer noteOn;
    noteOn.addEvent (juce::MidiMessage::noteOn (1, 60, static_cast<juce::uint8> (100)), 0);

    juce::Synthesiser stereoSynth;
    stereoSynth.setCurrentPlaybackSampleRate (48000.0);
    stereoSynth.addVoice (new SnesVoice());
    stereoSynth.addSound (new SnesSound (
        reinterpret_cast<const uint8_t*> (BinaryData::snes_ep_brr),
        BinaryData::snes_ep_brrSize, 57, 14080.0, 15, 0, 0, 26));

    juce::AudioBuffer<float> stereoBuffer (2, 256);
    stereoBuffer.clear();
    stereoSynth.renderNextBlock (stereoBuffer, noteOn, 0, stereoBuffer.getNumSamples());

    juce::Synthesiser monoSynth;
    monoSynth.setCurrentPlaybackSampleRate (48000.0);
    monoSynth.addVoice (new SnesVoice());
    monoSynth.addSound (new SnesSound (
        reinterpret_cast<const uint8_t*> (BinaryData::snes_ep_brr),
        BinaryData::snes_ep_brrSize, 57, 14080.0, 15, 0, 0, 26));

    juce::AudioBuffer<float> monoBuffer (1, 256);
    monoBuffer.clear();
    monoSynth.renderNextBlock (monoBuffer, noteOn, 0, monoBuffer.getNumSamples());

    CHECK (monoBuffer.getMagnitude (0, monoBuffer.getNumSamples())
           == Catch::Approx (stereoBuffer.getMagnitude (0, stereoBuffer.getNumSamples())).margin (0.0005f));
}

// ---------------------------------------------------------------------------
// SpcLoader tests
// ---------------------------------------------------------------------------

// Builds a minimal but fully valid SPC file in memory:
//   - DIR register = 0x01  →  sample directory at ARAM[0x100]
//   - Entry 0: brrStart=0x200, loopAddr=0x200
//   - One 9-byte BRR block at 0x200: header=0x03 (END|LOOP), 8 zero data bytes
//   - Voice 0: SRCN=0, ADSR1=0xFF (mode, AR=15, DR=7), ADSR2=0xFA (SL=7, SR=26)
static std::vector<uint8_t> makeSyntheticSpc()
{
    constexpr size_t kFileSize = 0x10180; // header + RAM + DSP + extra RAM
    std::vector<uint8_t> buf (kFileSize, 0);

    // Magic header
    const char* magic = "SNES-SPC700 Sound File Data v0.30";
    std::memcpy (buf.data(), magic, 33);

    uint8_t* ram = buf.data() + 0x100;
    uint8_t* dsp = buf.data() + 0x10100;

    // DSP: DIR = 1 (sample directory at ARAM[0x100])
    dsp[0x5D] = 0x01;

    // DSP voice 0: SRCN=0, ADSR mode on, AR=15, DR=7, SL=7, SR=26
    dsp[0x04] = 0x00; // SRCN
    dsp[0x05] = 0xFF; // ADSR1: bit7=1(mode), DR=7, AR=15
    dsp[0x06] = 0xFA; // ADSR2: SL=7, SR=26

    // Sample directory entry 0 at RAM[0x100]: brrStart=0x0200, loopAddr=0x0200
    ram[0x100] = 0x00;
    ram[0x101] = 0x02;
    ram[0x102] = 0x00;
    ram[0x103] = 0x02;

    // BRR block at RAM[0x200]: header END|LOOP, 8 zero data bytes
    ram[0x200] = 0x03; // END=1, LOOP=1

    return buf;
}

TEST_CASE ("SpcLoader parses a synthetic SPC", "[spc]")
{
    auto buf = makeSyntheticSpc();
    auto result = SpcLoader::parse (buf.data(), buf.size());

    REQUIRE (result.ok());
    REQUIRE (result.samples.size() == 1);

    auto& s = result.samples[0];
    CHECK (s.sourceIndex == 0);
    CHECK (s.brrData.size() == 9);
    CHECK (s.brrData[0] == 0x03); // END|LOOP header preserved
    CHECK (s.loopOffset == 0);
    CHECK (s.ar == 15);
    CHECK (s.dr == 7);
    CHECK (s.sl == 7);
    CHECK (s.sr == 26);
}

TEST_CASE ("SpcLoader rejects truncated data", "[spc]")
{
    auto buf = makeSyntheticSpc();
    buf.resize (buf.size() / 2);
    auto result = SpcLoader::parse (buf.data(), buf.size());
    CHECK_FALSE (result.ok());
}

TEST_CASE ("SpcLoader rejects wrong magic", "[spc]")
{
    auto buf = makeSyntheticSpc();
    buf[0] = 'X'; // corrupt magic
    auto result = SpcLoader::parse (buf.data(), buf.size());
    CHECK_FALSE (result.ok());
}

// Reads the real Super Mario World SPC from a local path.
// Tagged [.spc] so it is skipped by default; run with: ctest -R "SpcLoader real"
TEST_CASE ("SpcLoader real SMW SPC", "[.spc]")
{
    juce::File spcFile ("/tmp/smw_spc/super-mario-world-snes-[SPC-ID6737]/smw-01.spc");
    if (! spcFile.existsAsFile())
        SKIP ("SMW SPC file not found at " + spcFile.getFullPathName().toStdString());

    juce::MemoryBlock data;
    REQUIRE (spcFile.loadFileAsData (data));

    auto result = SpcLoader::parse (static_cast<const uint8_t*> (data.getData()),
                                    data.getSize());

    REQUIRE (result.ok());
    REQUIRE (result.samples.size() > 0);

    for (auto& s : result.samples)
    {
        // BRR data must be a whole number of 9-byte blocks
        CHECK (s.brrData.size() % 9 == 0);
        // Loop must fall on a block boundary within the data
        CHECK (s.loopOffset % 9 == 0);
        CHECK (s.loopOffset < static_cast<int> (s.brrData.size()));
    }

    INFO ("Extracted " << result.samples.size() << " samples from SMW SPC");
}
