#pragma once
#include <algorithm>
#include <array>
#include <cstdint>
#include <juce_audio_basics/juce_audio_basics.h>

// SnesEchoProcessor
//
// Emulates the SNES S-DSP echo unit.  Runs at the host sample rate (post-resampling),
// which is hardware-accurate: the SNES mixes all voices then applies echo to the result.
//
// Architecture:
//   - Ring buffer stores the dry+feedback signal, up to 240 ms at any sample rate
//   - 8-tap FIR filter applied across evenly-spaced positions in the delay buffer
//   - FIR output feeds back into the ring buffer (feedback) and also mixes into output (wet)
//
// Reference: reference/C700/EchoKernel.cpp (algorithm reference, LGPL — not copied verbatim)
class SnesEchoProcessor
{
public:
    // Call before any processing.  Allocates the ring buffer.
    void prepare (double sampleRate, int /*maxBlockSize*/)
    {
        sampleRate_ = sampleRate;
        // Maximum delay: 240 ms (SNES hardware limit at 32 kHz = 7680 samples)
        bufferSize_ = static_cast<int> (sampleRate * 0.240) + 1;
        echoL_.fill (0.0f);
        echoR_.fill (0.0f);
        writePos_ = 0;
    }

    // Update echo parameters. Safe to call from the audio thread between blocks.
    // firCoeffs: 8 signed 8-bit values in 1.7 fixed-point (divide by 128 for real gain).
    // Absolute sum of coefficients should stay ≤ 128 to avoid feedback runaway.
    // Positive EFB coefficient = warm reverb; negative = metallic ring.
    void setParams (float delayMs, float feedback, float mix, const std::array<int8_t, 8>& firCoeffs)
    {
        delayMs_ = delayMs;
        feedback_ = feedback;
        mix_ = mix;
        firCoeffs_ = firCoeffs;
    }

    void process (juce::AudioBuffer<float>& buffer, int startSample, int numSamples)
    {
        if (mix_ <= 0.0f || bufferSize_ < 2)
            return;

        int delaySamples = static_cast<int> (sampleRate_ * delayMs_ / 1000.0);
        delaySamples = std::clamp (delaySamples, 8, bufferSize_ - 1);
        int tapSpacing = std::max (1, delaySamples / 8);

        auto* L = buffer.getWritePointer (0);
        auto* R = buffer.getNumChannels() > 1 ? buffer.getWritePointer (1) : nullptr;

        for (int i = startSample; i < startSample + numSamples; ++i)
        {
            // Accumulate FIR output over 8 taps spaced tapSpacing samples apart
            float firL = 0.0f, firR = 0.0f;
            int readPos = (writePos_ - delaySamples + bufferSize_) % bufferSize_;

            for (int t = 0; t < 8; ++t)
            {
                int tap = (readPos - t * tapSpacing + bufferSize_ * 2) % bufferSize_;
                float c = static_cast<float> (firCoeffs_[t]) / 128.0f;
                firL += echoL_[tap] * c;
                firR += echoR_[tap] * c;
            }

            // Write ring buffer: dry signal + feedback from FIR
            echoL_[writePos_] = L[i] + firL * feedback_;
            echoR_[writePos_] = R ? (R[i] + firR * feedback_) : echoL_[writePos_];

            // Add wet echo to output
            L[i] += firL * mix_;
            if (R)
                R[i] += firR * mix_;

            writePos_ = (writePos_ + 1) % bufferSize_;
        }
    }

    void reset()
    {
        std::fill (echoL_.begin(), echoL_.end(), 0.0f);
        std::fill (echoR_.begin(), echoR_.end(), 0.0f);
        writePos_ = 0;
    }

private:
    double sampleRate_ = 44100.0;
    int bufferSize_ = 1;
    int writePos_ = 0;
    float delayMs_ = 50.0f;
    float feedback_ = 0.3f;
    float mix_ = 0.0f;
    std::array<int8_t, 8> firCoeffs_ { { 127, 0, 0, 0, 0, 0, 0, 0 } };

    static constexpr int kMaxEchoBufferSize = 46081; // 192 kHz * 0.240 + 1
    std::array<float, kMaxEchoBufferSize> echoL_ {}, echoR_ {};
};
