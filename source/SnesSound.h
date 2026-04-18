#pragma once
#include "SpcLoader.h"
#include <atomic>
#include <cstdint>
#include <juce_audio_basics/juce_audio_basics.h>
#include <vector>

class SnesSound : public juce::SynthesiserSound
{
public:
    // Index used to gate appliesToNote() for built-in (pre-loaded) sounds.
    // Pass soundIndex >= 0 to participate in the activeSoundIndex_ selection mechanism.
    // Pass soundIndex = kUnindexed (-1) to always respond (used for SPC-loaded sounds).
    static constexpr int kUnindexed = -1;

    // Shared atomic that selects which indexed sound responds to notes.
    // Write only from the message thread or before audio processing starts.
    // Read on the audio thread inside appliesToNote().
    static std::atomic<int> activeSoundIndex_;

    // BinaryData-embedded sample (C700 format: 2-byte LE loop offset + BRR body).
    // rootMidiNote: MIDI note the sample was recorded at (e.g. 57 = A3)
    // sampleRateHz: rate the BRR was recorded at (e.g. 14080.0)
    // soundIndex: pass a non-negative value to participate in indexed selection.
    SnesSound (const uint8_t* brrFileData, int fileSize, int rootMidiNote, double sampleRateHz, int ar = 15, int dr = 7, int sl = 7, int sr = 26, int soundIndex = kUnindexed)
        : brrData_ (brrFileData + 2), brrSize_ (fileSize - 2), loopOffset_ (static_cast<int> (brrFileData[0]) | (static_cast<int> (brrFileData[1]) << 8)), rootMidiNote_ (rootMidiNote), sampleRate_ (sampleRateHz), ar_ (ar), dr_ (dr), sl_ (sl), sr_ (sr), soundIndex_ (soundIndex)
    {
        jassert (fileSize >= 2);
    }

    // SPC-extracted sample. brrData is copied into ownedBrrData_ for ownership.
    // Root note and sample rate are not available in SPC files — supply manually.
    // Default root=C4, sampleRate=32000 Hz plays the sample at native SNES speed on C4.
    // SPC sounds use kUnindexed so they always respond (the synth holds only one at a time).
    SnesSound (const SpcSample& sample,
        int rootMidiNote = 60,
        double sampleRateHz = 32000.0,
        int ar = 15,
        int dr = 7,
        int sl = 7,
        int sr = 26)
        : ownedBrrData_ (sample.brrData), brrData_ (ownedBrrData_.data()), brrSize_ (static_cast<int> (ownedBrrData_.size())), loopOffset_ (sample.loopOffset), rootMidiNote_ (rootMidiNote), sampleRate_ (sampleRateHz), ar_ (ar), dr_ (dr), sl_ (sl), sr_ (sr), soundIndex_ (kUnindexed)
    {
        jassert (!ownedBrrData_.empty());
    }

    // Returns true if this sound should respond to new notes.
    // Indexed sounds (soundIndex_ >= 0) respond only when activeSoundIndex_ matches.
    // Unindexed sounds (soundIndex_ == kUnindexed) always respond.
    bool appliesToNote (int) override
    {
        return soundIndex_ == kUnindexed || soundIndex_ == activeSoundIndex_.load (std::memory_order_relaxed);
    }

    bool appliesToChannel (int) override { return true; }

    const uint8_t* getBrrData() const noexcept { return brrData_; }
    int getBrrSize() const noexcept { return brrSize_; }
    int getLoopOffset() const noexcept { return loopOffset_; }
    int getRootNote() const noexcept { return rootMidiNote_; }
    double getSampleRate() const noexcept { return sampleRate_; }
    int getAR() const noexcept { return ar_; }
    int getDR() const noexcept { return dr_; }
    int getSL() const noexcept { return sl_; }
    int getSR() const noexcept { return sr_; }
    int getSoundIndex() const noexcept { return soundIndex_; }

    void setAdsr (int ar, int dr, int sl, int sr) noexcept
    {
        ar_ = ar;
        dr_ = dr;
        sl_ = sl;
        sr_ = sr;
    }

private:
    std::vector<uint8_t> ownedBrrData_; // non-empty for SPC-loaded samples; empty for BinaryData ones
    const uint8_t* brrData_;
    int brrSize_;
    int loopOffset_;
    int rootMidiNote_;
    double sampleRate_;
    int ar_, dr_, sl_, sr_;
    int soundIndex_; // kUnindexed or a non-negative index for selection via activeSoundIndex_

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (SnesSound)
};
