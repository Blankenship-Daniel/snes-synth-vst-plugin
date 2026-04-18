#pragma once
#include <cstdint>
#include <string>
#include <vector>

// One BRR sample extracted from an SPC file's sample directory.
// Root MIDI note and sample rate are NOT stored in SPC files — callers must
// supply those separately (or accept the defaults in SnesSound's constructor).
struct SpcSample
{
    int sourceIndex; // Source directory index (0–255)
    std::vector<uint8_t> brrData; // Raw BRR bytes (no C700 2-byte prefix)
    int loopOffset; // Byte offset of loop point within brrData
    int ar, dr, sl, sr; // ADSR from first voice that uses this sample
};

class SpcLoader
{
public:
    struct Result
    {
        std::vector<SpcSample> samples;
        std::string error; // empty on success
        bool ok() const noexcept { return error.empty(); }
    };

    // Parse raw bytes of an SPC file. Returns extracted samples or an error string.
    static Result parse (const uint8_t* data, size_t size);

private:
    // Byte offsets within an SPC file
    static constexpr size_t kRamOffset = 0x100;
    static constexpr size_t kRamSize = 65536;
    static constexpr size_t kDspOffset = 0x10100;
    static constexpr size_t kDspSize = 128;
    static constexpr size_t kMinFileSize = kDspOffset + kDspSize;

    // DSP register indices
    static constexpr int kDspRegDir = 0x5D; // Source directory base page

    // Per-voice DSP register offsets (voice N base = N * 0x10)
    static constexpr int kVxSRCN = 0x4; // Source/sample number
    static constexpr int kVxADSR1 = 0x5; // AR[3:0] | DR[6:4] | ADSR_en[7]
    static constexpr int kVxADSR2 = 0x6; // SR[4:0] | SL[7:5]
};
