#include "PluginProcessor.h"
#include "PluginEditor.h"
#include "SpcLoader.h"

// Out-of-line definition for the static atomic that gates built-in sound selection.
std::atomic<int> SnesSound::activeSoundIndex_ { 0 };

PluginProcessor::PluginProcessor()
    : AudioProcessor (BusesProperties()
              .withOutput ("Output", juce::AudioChannelSet::stereo(), true)),
      apvts_ (*this, nullptr, "State", createParameterLayout())
{
    for (int i = 0; i < kNumVoices; ++i)
    {
        auto* voice = new SnesVoice();
        voices_[i] = voice;
        synth_.addVoice (voice); // Synthesiser takes ownership
    }

    // Pre-load all built-in sounds at construction time so processBlock never allocates.
    // Each sound is assigned a stable soundIndex_ and responds only when activeSoundIndex_
    // matches — switched via SnesSound::activeSoundIndex_.store() on the message thread.
    synth_.addSound (new SnesSound (
        reinterpret_cast<const uint8_t*> (BinaryData::snes_ep_brr),
        BinaryData::snes_ep_brrSize,
        57, // root MIDI note: A3 (440 * pow(2, -12/12) = 220 Hz... actually A3 = 220Hz, MIDI 57)
        14080.0, // BRR sample rate
        15, // ar: fastest attack (~1ms)
        0, // dr: slowest decay
        7, // sl: full sustain level (sl=7 = 100%, sl=0 = 12.5%)
        0, // sr: hold (sr=0 = no sustain decay)
        0)); // soundIndex = 0 (EP)

    synth_.addSound (new SnesSound (
        reinterpret_cast<const uint8_t*> (BinaryData::snes_organ_brr),
        BinaryData::snes_organ_brrSize,
        57,
        14080.0,
        15,
        0,
        7,
        0,
        1)); // soundIndex = 1 (Organ)

    // Ensure the atomic starts consistent with currentSoundIndex_.
    SnesSound::activeSoundIndex_.store (currentSoundIndex_, std::memory_order_relaxed);

    synth_.setNoteStealingEnabled (true);
}

PluginProcessor::~PluginProcessor() {}

juce::AudioProcessorValueTreeState::ParameterLayout PluginProcessor::createParameterLayout()
{
    juce::AudioProcessorValueTreeState::ParameterLayout layout;
    layout.add (std::make_unique<juce::AudioParameterInt> ("ar", "Attack Rate", 0, 15, 15));
    layout.add (std::make_unique<juce::AudioParameterInt> ("dr", "Decay Rate", 0, 7, 0));
    layout.add (std::make_unique<juce::AudioParameterInt> ("sl", "Sustain Level", 0, 7, 7));
    layout.add (std::make_unique<juce::AudioParameterInt> ("sr", "Sustain Rate", 0, 31, 26));
    layout.add (std::make_unique<juce::AudioParameterInt> ("sample", "Sample", 0, 1, 0));
    layout.add (std::make_unique<juce::AudioParameterFloat> (
        "echoMix", "Echo Mix", juce::NormalisableRange<float> (0.0f, 1.0f, 0.01f), 0.0f));
    layout.add (std::make_unique<juce::AudioParameterFloat> (
        "echoDelay", "Echo Delay", juce::NormalisableRange<float> (0.0f, 240.0f, 1.0f), 50.0f));
    layout.add (std::make_unique<juce::AudioParameterFloat> (
        "echoFeedback", "Echo Feedback", juce::NormalisableRange<float> (0.0f, 0.95f, 0.01f), 0.3f));
    return layout;
}

const juce::String PluginProcessor::getName() const { return JucePlugin_Name; }

bool PluginProcessor::acceptsMidi() const
{
#if JucePlugin_WantsMidiInput
    return true;
#else
    return false;
#endif
}

bool PluginProcessor::producesMidi() const
{
#if JucePlugin_ProducesMidiOutput
    return true;
#else
    return false;
#endif
}

bool PluginProcessor::isMidiEffect() const
{
#if JucePlugin_IsMidiEffect
    return true;
#else
    return false;
#endif
}

double PluginProcessor::getTailLengthSeconds() const { return 2.0; }

int PluginProcessor::getNumPrograms() { return 1; }
int PluginProcessor::getCurrentProgram() { return 0; }
void PluginProcessor::setCurrentProgram (int) {}
const juce::String PluginProcessor::getProgramName (int) { return {}; }
void PluginProcessor::changeProgramName (int, const juce::String&) {}

void PluginProcessor::prepareToPlay (double sampleRate, int samplesPerBlock)
{
    synth_.setCurrentPlaybackSampleRate (sampleRate);
    echoProcessor_.prepare (sampleRate, samplesPerBlock);
    resetSynthState();
}

void PluginProcessor::releaseResources()
{
    echoProcessor_.reset();
    resetSynthState();
}

bool PluginProcessor::isBusesLayoutSupported (const BusesLayout& layouts) const
{
    return layouts.getMainOutputChannelSet() == juce::AudioChannelSet::stereo()
           || layouts.getMainOutputChannelSet() == juce::AudioChannelSet::mono();
}

void PluginProcessor::processBlock (juce::AudioBuffer<float>& buffer,
    juce::MidiBuffer& midiMessages)
{
    juce::ScopedNoDenormals noDenormals;
    buffer.clear();

    // Inject virtual keyboard events (standalone mode on-screen keyboard)
    keyboardState_.processNextMidiBuffer (midiMessages, 0, buffer.getNumSamples(), true);

    // Read ADSR params
    int ar = static_cast<int> (*apvts_.getRawParameterValue ("ar"));
    int dr = static_cast<int> (*apvts_.getRawParameterValue ("dr"));
    int sl = static_cast<int> (*apvts_.getRawParameterValue ("sl"));
    int sr = static_cast<int> (*apvts_.getRawParameterValue ("sr"));

    // Built-in sample selector — switch EP/Organ when param changes.
    // This is RT-safe: no heap allocation. We store the new index into the shared atomic
    // so SnesSound::appliesToNote() starts gating the correct sound, then kill active notes.
    // Bypassed in SPC mode so an SPC load is not overwritten by the audio thread.
    int sampleIndex = static_cast<int> (*apvts_.getRawParameterValue ("sample"));
    if (!inSpcMode_ && sampleIndex != currentSoundIndex_)
    {
        currentSoundIndex_ = sampleIndex;
        SnesSound::activeSoundIndex_.store (sampleIndex, std::memory_order_relaxed);
        synth_.allNotesOff (0, false);
    }

    // Update ADSR on the currently active built-in sound (no-op in SPC mode — SPC
    // sounds carry their own ADSR from the SPC file).
    if (!inSpcMode_)
    {
        for (int i = 0; i < synth_.getNumSounds(); ++i)
        {
            if (auto* sound = dynamic_cast<SnesSound*> (synth_.getSound (i).get()))
            {
                if (sound->getSoundIndex() == currentSoundIndex_)
                {
                    sound->setAdsr (ar, dr, sl, sr);
                    break;
                }
            }
        }
    }

    synth_.renderNextBlock (buffer, midiMessages, 0, buffer.getNumSamples());

    // Echo / FIR post-processing (SNES-style, runs at host sample rate)
    float echoMix = *apvts_.getRawParameterValue ("echoMix");
    float echoDelay = *apvts_.getRawParameterValue ("echoDelay");
    float echoFeedback = *apvts_.getRawParameterValue ("echoFeedback");
    const std::array<int8_t, 8> firCoeffs { { 80, 40, 0, -20, 0, 5, 0, -3 } };
    echoProcessor_.setParams (echoDelay, echoFeedback, echoMix, firCoeffs);
    echoProcessor_.process (buffer, 0, buffer.getNumSamples());
}

float PluginProcessor::getVoiceLevel (int voiceIndex) const noexcept
{
    if (voiceIndex < 0 || voiceIndex >= kNumVoices || voices_[voiceIndex] == nullptr)
        return 0.0f;
    return voices_[voiceIndex]->getEnvelopeLevel();
}

SnesEnvState PluginProcessor::getVoicePhase (int voiceIndex) const noexcept
{
    if (voiceIndex < 0 || voiceIndex >= kNumVoices || voices_[voiceIndex] == nullptr)
        return SnesEnvState::Release;
    return voices_[voiceIndex]->getEnvPhase();
}

int PluginProcessor::getVoiceNote (int voiceIndex) const noexcept
{
    if (voiceIndex < 0 || voiceIndex >= kNumVoices || voices_[voiceIndex] == nullptr)
        return -1;
    return voices_[voiceIndex]->getMidiNote();
}

bool PluginProcessor::hasEditor() const { return true; }

juce::AudioProcessorEditor* PluginProcessor::createEditor()
{
    return new PluginEditor (*this);
}

void PluginProcessor::getStateInformation (juce::MemoryBlock& destData)
{
    auto state = apvts_.copyState();
    std::unique_ptr<juce::XmlElement> xml (state.createXml());
    copyXmlToBinary (*xml, destData);
}

void PluginProcessor::setStateInformation (const void* data, int sizeInBytes)
{
    std::unique_ptr<juce::XmlElement> xml (getXmlFromBinary (data, sizeInBytes));
    if (xml != nullptr && xml->hasTagName (apvts_.state.getType()))
        apvts_.replaceState (juce::ValueTree::fromXml (*xml));
}

void PluginProcessor::resetSynthState() noexcept
{
    keyboardState_.reset();

    for (auto* voice : voices_)
        if (voice != nullptr)
            voice->reset();
}

void PluginProcessor::activateSpcSample (int index)
{
    jassert (index >= 0 && index < static_cast<int> (spcSamples_.size()));
    const auto& s = spcSamples_[index];
    synth_.allNotesOff (0, false);

    // Remove any previously added SPC sounds (built-in sounds at indices 0 and 1 stay).
    // We identify SPC sounds by soundIndex_ == kUnindexed.
    for (int i = synth_.getNumSounds() - 1; i >= 0; --i)
    {
        if (auto* sound = dynamic_cast<SnesSound*> (synth_.getSound (i).get()))
        {
            if (sound->getSoundIndex() == SnesSound::kUnindexed)
                synth_.removeSound (i);
        }
    }

    // Disable built-in sounds by setting activeSoundIndex_ to a value that matches none.
    SnesSound::activeSoundIndex_.store (SnesSound::kUnindexed, std::memory_order_relaxed);

    // Add the new SPC sound (kUnindexed => always responds via appliesToNote).
    // Root note C4, native 32 kHz — callers can override once tuning UI exists.
    synth_.addSound (new SnesSound (s, 60, 32000.0, s.ar, s.dr, s.sl, s.sr));
}

juce::String PluginProcessor::loadFromSpc (const juce::File& spcFile)
{
    juce::MemoryBlock fileData;
    if (!spcFile.loadFileAsData (fileData))
        return "Could not read file: " + spcFile.getFullPathName();

    auto result = SpcLoader::parse (static_cast<const uint8_t*> (fileData.getData()),
        fileData.getSize());
    if (!result.ok())
        return juce::String (result.error);

    spcSamples_ = std::move (result.samples);
    inSpcMode_.store (true);
    activateSpcSample (0);
    return {};
}

void PluginProcessor::setSpcSampleIndex (int index)
{
    if (index < 0 || index >= static_cast<int> (spcSamples_.size()))
        return;
    activateSpcSample (index);
}

juce::AudioProcessor* JUCE_CALLTYPE createPluginFilter()
{
    return new PluginProcessor();
}
