#pragma once

#include <juce_core/juce_core.h>

#include <array>
#include <cmath>

namespace asampler
{
    // Four-pole (24 dB/octave) transistor-ladder filter, low-pass or
    // high-pass, with drive. The four one-pole stages are trapezoidal (TPT),
    // and the resonance feedback is solved without the usual one-sample delay
    // (Zavalishin, "The Art of VA Filter Design"), so tuning and resonance stay
    // put at high cutoffs. The tanh on the input to the ladder is what gives
    // the warm, compressing character; it is outside the solved loop, which
    // keeps the filter cheap enough to run per voice.
    //
    // Per-sample, two channels, no allocation. Header-only.
    class LadderFilter
    {
    public:
        enum class Type { LowPass, HighPass };

        void prepare (double sampleRate) noexcept
        {
            sr = sampleRate > 0.0 ? sampleRate : 44100.0;
            reset();
            setCutoff (cutoffHz);
        }

        void reset() noexcept
        {
            for (auto& ch : state)
                ch.fill (0.0f);
        }

        void setType (Type t) noexcept { type = t; }

        void setCutoff (float hz) noexcept
        {
            const float nyquist = static_cast<float> (sr * 0.5);
            cutoffHz = juce::jlimit (20.0f, nyquist * 0.98f, hz);
            const double g = std::tan (juce::MathConstants<double>::pi * cutoffHz / sr);
            G = static_cast<float> (g / (1.0 + g));
        }

        // The pad's resonance control is a filter Q (0.707 = no peak, 10 =
        // ringing); map it onto the ladder's feedback 0..~3.8, where 4 would
        // self-oscillate.
        void setResonanceFromQ (float q) noexcept
        {
            const float qq = juce::jmax (0.1f, q);
            k = juce::jlimit (0.0f, 3.8f, 4.0f * (1.0f - 0.707f / qq));
        }

        // 0..1: input gain from 0 to +24 dB into the tanh.
        void setDrive (float amount) noexcept
        {
            drive    = juce::jlimit (0.0f, 1.0f, amount);
            driveLin = std::pow (10.0f, drive * 24.0f / 20.0f);
            // tanh compresses what drive adds; the square root brings the
            // level back near the dry level without cancelling the character.
            driveMakeup = 1.0f / std::sqrt (driveLin);
        }

        float processSample (int channel, float x) noexcept
        {
            auto& s = state[(std::size_t) (channel & 1)];
            const float oneMinusG = 1.0f - G;

            // Each stage is y = G * in + (1 - G) * s, so the cascade's output
            // is G^4 * u + S, with S from the stage states alone.
            const float G2 = G * G;
            const float G4 = G2 * G2;
            const float S  = oneMinusG * (G2 * G * s[0] + G2 * s[1] + G * s[2] + s[3]);
            const float y4 = (G4 * x + S) / (1.0f + k * G4);

            float u = x - k * y4;
            u = std::tanh (u * driveLin) * driveMakeup;

            // Run the four stages with the resolved input.
            float in = u;
            std::array<float, 4> y {};
            for (int i = 0; i < 4; ++i)
            {
                const float v = (in - s[(std::size_t) i]) * G;
                y[(std::size_t) i] = v + s[(std::size_t) i];
                s[(std::size_t) i] = y[(std::size_t) i] + v;
                in = y[(std::size_t) i];
            }

            // Low-pass loses bass as resonance rises; make part of it up, as
            // hardware does. The high-pass passband sits above the feedback's
            // reach, so it needs none.
            if (type == Type::LowPass)
                return y[3] * (1.0f + 0.5f * k);

            // High-pass from the same stages: the binomial mix (1 - H)^4,
            // with stage n's output standing for H^n.
            return u - 4.0f * y[0] + 6.0f * y[1] - 4.0f * y[2] + y[3];
        }

    private:
        double sr          = 44100.0;
        float  cutoffHz    = 20000.0f;
        float  G           = 0.5f;
        float  k           = 0.0f;
        float  drive       = 0.0f;
        float  driveLin    = 1.0f;
        float  driveMakeup = 1.0f;
        Type   type        = Type::LowPass;
        std::array<std::array<float, 4>, 2> state {};
    };
}
