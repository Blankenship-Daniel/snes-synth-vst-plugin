#include "helpers/test_helpers.h"

#include <PluginProcessor.h>
#include <catch2/catch_approx.hpp>
#include <catch2/catch_test_macros.hpp>
#include <catch2/matchers/catch_matchers_string.hpp>

namespace
{
float renderBlock (PluginProcessor& plugin, juce::MidiBuffer midiMessages, int sampleCount = 512)
{
    juce::AudioBuffer<float> buffer (2, sampleCount);
    buffer.clear();

    plugin.processBlock (buffer, midiMessages);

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

TEST_CASE ("Plugin state restores persisted output level", "[state]")
{
    PluginProcessor sourcePlugin;
    auto& sourceState = sourcePlugin.getValueTreeState();
    auto* sourceParameter = sourceState.getParameter ("outputLevel");

    REQUIRE (sourceParameter != nullptr);

    sourceParameter->setValueNotifyingHost (sourceParameter->convertTo0to1 (0.35f));

    juce::MemoryBlock stateData;
    sourcePlugin.getStateInformation (stateData);

    PluginProcessor restoredPlugin;
    restoredPlugin.setStateInformation (stateData.getData(), static_cast<int> (stateData.getSize()));

    const auto restoredValue = restoredPlugin.getValueTreeState().getRawParameterValue ("outputLevel")->load();
    CHECK (restoredValue == Catch::Approx (0.35f).margin (0.001f));
}

TEST_CASE ("Plugin editor can be created", "[editor]")
{
    runWithinPluginEditor ([&] (PluginProcessor& plugin) {
        REQUIRE (plugin.getActiveEditor() != nullptr);
    });
}
