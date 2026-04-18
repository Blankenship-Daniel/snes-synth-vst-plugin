#include "SpcLoader.h"
#include <algorithm>
#include <cstring>

// SPC magic string (33 bytes, no null terminator)
static constexpr char kMagic[] = "SNES-SPC700 Sound File Data v0.30";
static constexpr size_t kMagicLen = 33;

// ADSR values decoded from a voice's DSP registers.
struct VoiceAdsr
{
    int ar, dr, sl, sr;
};

SpcLoader::Result SpcLoader::parse (const uint8_t* data, size_t size)
{
    if (size < kMinFileSize)
        return { {}, "File too small to be a valid SPC (need at least 65920 bytes)" };

    if (std::memcmp (data, kMagic, kMagicLen) != 0)
        return { {}, "Not a valid SPC file (magic header mismatch)" };

    const uint8_t* ram = data + kRamOffset;
    const uint8_t* dsp = data + kDspOffset;

    // DIR register ($5D): base page for the sample directory.
    // dirBase = DIR * 256 — address in ARAM where the sample table lives.
    int dirBase = dsp[kDspRegDir] * 0x100;
    if (dirBase + 4 > 0x10000)
        return { {}, "Sample directory base address is out of ARAM range" };

    // Build a per-source-index ADSR map from the 8 active voice registers.
    // VxADSR1: bit7=ADSR_en, bits6:4=DR, bits3:0=AR
    // VxADSR2: bits7:5=SL, bits4:0=SR
    VoiceAdsr adsrBySrc[256] {};
    bool adsrFound[256] {};

    for (int v = 0; v < 8; ++v)
    {
        int base = v * 0x10;
        int srcn = dsp[base + kVxSRCN];
        if (adsrFound[srcn])
            continue;

        uint8_t adsr1 = dsp[base + kVxADSR1];
        uint8_t adsr2 = dsp[base + kVxADSR2];
        bool adsrMode = (adsr1 & 0x80) != 0;
        adsrBySrc[srcn] = { adsr1 & 0x0F,
            (adsr1 >> 4) & 0x07,
            (adsr2 >> 5) & 0x07,
            adsrMode ? (adsr2 & 0x1F) : 0 };
        adsrFound[srcn] = true;
    }

    std::vector<SpcSample> samples;
    std::vector<int> seenStarts; // deduplicate by BRR start address

    for (int i = 0; i < 256; ++i)
    {
        int entryAddr = dirBase + i * 4;
        if (entryAddr + 4 > 0x10000)
            break;

        int brrStart = ram[entryAddr + 0] | (ram[entryAddr + 1] << 8);
        int loopAddr = ram[entryAddr + 2] | (ram[entryAddr + 3] << 8);

        // Validity checks:
        // - ARAM[0x000–0x0FF] is SPC700 zero page / stack — never a BRR start address.
        // - Loop must be at or after the start address, on a 9-byte block boundary.
        // - At least one complete block must fit within ARAM.
        if (brrStart < 0x100)
            continue;
        if (loopAddr < brrStart)
            continue;
        if ((loopAddr - brrStart) % 9 != 0)
            continue;
        if (brrStart + 9 > 0x10000)
            continue;

        // Deduplicate entries that share the same BRR start address.
        if (std::find (seenStarts.begin(), seenStarts.end(), brrStart) != seenStarts.end())
            continue;
        seenStarts.push_back (brrStart);

        // Walk 9-byte BRR blocks until the END flag (bit 0 of header) is set.
        // Cap at kMaxBlocks to guard against malformed or looping data.
        static constexpr int kMaxBlocks = 4096; // ~3 seconds at 32 kHz
        std::vector<uint8_t> brrData;
        int ptr = brrStart;

        for (int block = 0; block < kMaxBlocks; ++block)
        {
            if (ptr + 9 > 0x10000)
                break;
            for (int b = 0; b < 9; ++b)
                brrData.push_back (ram[ptr + b]);
            bool endFlag = (ram[ptr] & 0x01) != 0;
            ptr += 9;
            if (endFlag)
                break;
        }

        if (brrData.empty())
            continue;

        // Compute loop offset within brrData. If loopAddr falls outside the
        // extracted range (e.g. we hit kMaxBlocks), fall back to 0.
        int loopOffset = 0;
        int loopCandidate = loopAddr - brrStart;
        if (loopCandidate >= 0 && loopCandidate < static_cast<int> (brrData.size()))
            loopOffset = loopCandidate;

        // Use ADSR from the first voice that references this source, or safe defaults.
        int ar = 15, dr = 0, sl = 7, sr = 0;
        if (adsrFound[i])
        {
            ar = adsrBySrc[i].ar;
            dr = adsrBySrc[i].dr;
            sl = adsrBySrc[i].sl;
            sr = adsrBySrc[i].sr;
        }

        samples.push_back ({ i, std::move (brrData), loopOffset, ar, dr, sl, sr });
    }

    if (samples.empty())
        return { {}, "No valid BRR samples found in SPC file" };

    return { std::move (samples), {} };
}
