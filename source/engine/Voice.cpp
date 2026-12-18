#include "Voice.h"
#include "Sample.h"
#include "Lfo.h"
#include "Saturation.h"

#include <cmath>
#include <vector>

namespace asampler
{
    namespace
    {
        // Nudge `idx` to the nearest sample (within `maxSearch`) where the
        // mono-summed waveform crosses zero, staying inside [lo, hi]. Used to
        // silence the click that a start/end/loop boundary in the middle of a
        // waveform would otherwise produce. Falls back to the original index
        // when no crossing is found nearby.
        int snapIndexToZeroCrossing (const float* const* channels, int numChannels,
                                     int idx, int lo, int hi, int maxSearch) noexcept
        {
            idx = juce::jlimit (lo, hi, idx);
            if (numChannels <= 0 || hi <= lo)
                return idx;

            auto monoAt = [channels, numChannels] (int i) noexcept
            {
                float s = 0.0f;
                for (int c = 0; c < numChannels; ++c)
                    s += channels[c][i];
                return s;
            };

            const float here = monoAt (idx);
            if (here == 0.0f)
                return idx;

            for (int d = 1; d <= maxSearch; ++d)
            {
                const int up = idx + d;
                if (up < hi && (monoAt (up) == 0.0f || (monoAt (up) * monoAt (up - 1)) < 0.0f))
                    return up;

                const int dn = idx - d;
                if (dn > lo && (monoAt (dn) == 0.0f || (monoAt (dn) * monoAt (dn + 1)) < 0.0f))
                    return dn;
            }
            return idx;
        }

        // ---- Band-limited reading for pitched-up playback -------------------
        //
        // Reading a sample faster than its own rate (pitching up, or playing a
        // 48 kHz file in a 44.1 kHz session) folds everything above the new
        // Nyquist back down as aliasing: harsh, inharmonic grit on hats and
        // vocals. Cubic interpolation can't prevent that, because it doesn't
        // filter. So pitched-up voices read through a windowed-sinc low-pass
        // whose cutoff follows the playback ratio, the way commercial
        // samplers do.
        //
        // Below kSincMinSpeed (about +2 semitones) the voice keeps the cheap
        // cubic path: whatever folds there lands above ~19 kHz, and that
        // range covers the very common case of a 48 kHz file in a 44.1 kHz
        // session, so most drum hits never pay for the long kernel.
        constexpr int   kSincZeroCrossings = 16;     // kernel half-width, in zero crossings
        constexpr double kSincBeta         = 6.5;    // Kaiser shape: ~68 dB stopband
        constexpr float kSincCutoff        = 0.88f;  // centre of the transition, so the stopband starts at the new Nyquist
        constexpr float kSincMinSpeed      = 1.12f;  // ~ +2 semitones
        constexpr float kMaxSincRatio      = 4.0f;   // beyond +2 octaves the kernel stops widening

        double besselI0 (double x) noexcept
        {
            // Power series; converges quickly for the arguments a Kaiser
            // window needs. (std::cyl_bessel_i isn't available on libc++.)
            double sum = 1.0, term = 1.0;
            const double q = x * x * 0.25;
            for (int k = 1; k < 64; ++k)
            {
                term *= q / static_cast<double> (k * k);
                sum  += term;
                if (term < sum * 1.0e-12)
                    break;
            }
            return sum;
        }

        // Kaiser-windowed sinc evaluated at x zero crossings from its centre.
        double windowedSinc (double x) noexcept
        {
            x = std::abs (x);
            if (x >= kSincZeroCrossings)
                return 0.0;
            const double r    = x / kSincZeroCrossings;
            const double sinc = (x < 1.0e-9) ? 1.0
                                             : std::sin (juce::MathConstants<double>::pi * x)
                                                   / (juce::MathConstants<double>::pi * x);
            static const double i0Beta = besselI0 (kSincBeta);
            return sinc * besselI0 (kSincBeta * std::sqrt (juce::jmax (0.0, 1.0 - r * r))) / i0Beta;
        }

        // Precomputed polyphase filters, one bank per playback speed step.
        //
        // Evaluating the kernel per tap per sample costs more than a whole
        // voice should. Instead each bank holds the kernel for one cutoff,
        // sampled at kSincPhases fractional positions; a read picks its bank
        // by speed, its two nearest phases by the fractional read position,
        // and blends them — a multiply-add per tap. Banks are spaced 2% apart
        // in speed, so the cutoff is never more than 1% off where it should
        // be. Every phase is normalised to unity gain so DC passes exactly.
        constexpr int    kSincPhases    = 128;
        constexpr double kSincBankStep  = 1.02;

        struct SincBank
        {
            int half = 0;                 // taps either side of the read position
            int taps = 0;                 // 2 * half
            std::vector<float> coeffs;    // (kSincPhases + 1) rows of `taps`
        };

        struct SincBanks
        {
            std::vector<SincBank> banks;
            double logStep = std::log (kSincBankStep);

            const SincBank& forSpeed (float speed) const noexcept
            {
                const double r = juce::jlimit (static_cast<double> (kSincMinSpeed),
                                               static_cast<double> (kMaxSincRatio),
                                               static_cast<double> (speed));
                const int i = static_cast<int> (std::log (r / kSincMinSpeed) / logStep + 0.5);
                return banks[(std::size_t) juce::jlimit (0, (int) banks.size() - 1, i)];
            }
        };

        const SincBanks& sincBanks()
        {
            static const SincBanks built = []
            {
                SincBanks b;
                const int count = static_cast<int> (std::ceil (std::log (kMaxSincRatio / kSincMinSpeed)
                                                               / b.logStep)) + 1;
                b.banks.resize ((std::size_t) count);

                for (int i = 0; i < count; ++i)
                {
                    const double speed  = kSincMinSpeed * std::pow (kSincBankStep, i);
                    const double cutoff = kSincCutoff / juce::jmin (speed, static_cast<double> (kMaxSincRatio));

                    auto& bank = b.banks[(std::size_t) i];
                    bank.half = static_cast<int> (std::ceil (kSincZeroCrossings / cutoff));
                    bank.taps = 2 * bank.half;
                    bank.coeffs.assign ((std::size_t) ((kSincPhases + 1) * bank.taps), 0.0f);

                    for (int ph = 0; ph <= kSincPhases; ++ph)
                    {
                        // Tap k sits at source index centre - half + 1 + k, so
                        // its distance from the read position is
                        // frac + half - 1 - k.
                        const double frac = static_cast<double> (ph) / kSincPhases;
                        float* row = bank.coeffs.data() + (std::size_t) (ph * bank.taps);

                        double sum = 0.0;
                        for (int k = 0; k < bank.taps; ++k)
                        {
                            const double w = windowedSinc ((frac + bank.half - 1 - k) * cutoff);
                            row[k] = static_cast<float> (w);
                            sum += w;
                        }
                        for (int k = 0; k < bank.taps; ++k)
                            row[k] = static_cast<float> (row[k] / sum);
                    }
                }
                return b;
            }();
            return built;
        }
    }

    void Voice::prepare (double sr)
    {
        hostRate = sr;
        envelope.setSampleRate (sr);

        filterEnv.setSampleRate (sr);

        smoothedGain  .reset (sr, kSmoothingSeconds);
        smoothedPan   .reset (sr, kSmoothingSeconds);
        smoothedCutoff.reset (sr, kSmoothingSeconds);
        smoothedModWheel.reset (sr, kSmoothingSeconds);

        sincBanks();   // build the shared filters here, never on the audio thread

        juce::dsp::ProcessSpec spec { sr, /*maxBlockSize*/ 1, /*numChannels*/ 2 };
        filter.prepare (spec);
        filter.reset();
        ladder.prepare (sr);
    }

    void Voice::start (std::shared_ptr<const Sample> src,
                       int triggerNote,
                       int rootNote,
                       const VoiceConfig& cfg)
    {
        source = std::move (src);
        killFadeTotal = 0;
        livePitchBase  = cfg.livePitchBase;
        livePitchNow   = cfg.livePitchBase;
        livePitchScale = 1.0;
        killFadeLeft  = 0;

        const double semitones = static_cast<double> (triggerNote - rootNote)
                               + static_cast<double> (cfg.pitchSemitones);
        const double pitchScale = std::pow (2.0, semitones / 12.0);
        const double srRatio    = (source != nullptr ? source->getSourceSampleRate() : hostRate) / hostRate;
        basePitchRatio          = pitchScale * srRatio;
        pitchBendSemitones      = cfg.pitchBendSemitones;
        pitchBendScale          = std::pow (2.0, static_cast<double> (cfg.pitchBendSemitones) / 12.0);
        direction               = cfg.reverse ? -1.0 : 1.0;
        baseDirection           = direction;

        // Initialise glide. If either input is zero/non-positive, glide is
        // off and the voice plays at its natural pitch from sample zero.
        if (cfg.glideStartSemitones != 0.0f && cfg.glideTimeMs > 0.0f)
        {
            glideSemitones        = static_cast<double> (cfg.glideStartSemitones);
            glideRemainingSamples = juce::jmax (1, juce::roundToInt (
                                                       static_cast<double> (cfg.glideTimeMs)
                                                       * 0.001 * hostRate));
            // Walk the semitone offset linearly to zero, converting to a ratio
            // each sample. Constant musical rate, unlike lerping the ratio.
            glideSemitoneStep     = -glideSemitones / static_cast<double> (glideRemainingSamples);
            glideScale            = std::pow (2.0, glideSemitones / 12.0);
        }
        else
        {
            glideSemitones        = 0.0;
            glideSemitoneStep     = 0.0;
            glideScale            = 1.0;
            glideRemainingSamples = 0;
        }

        updatePitchRatio();

        // Clamp start/end into a usable window. Linear interpolation needs
        // idx+1 in range, so the last addressable frame is srcSamples-2.
        const int srcSamples = (source != nullptr) ? source->getNumSamples() : 0;
        if (srcSamples >= 2)
        {
            const float s = juce::jlimit (0.0f, 1.0f, cfg.startNorm);
            const float e = juce::jlimit (0.0f, 1.0f, cfg.endNorm);
            startIdx = juce::jlimit (0, srcSamples - 2,
                                     static_cast<int> (s * static_cast<float> (srcSamples - 1)));
            endIdx   = juce::jlimit (startIdx + 1, srcSamples - 1,
                                     static_cast<int> (e * static_cast<float> (srcSamples - 1)));

            // Optional zero-crossing snap on the window boundaries. Search a
            // few ms either side so the nudge is inaudible in position but
            // removes the boundary click. Keep endIdx strictly above startIdx.
            if (cfg.snapToZeroCrossings && source != nullptr)
            {
                const int maxSearch = juce::jmax (1, static_cast<int> (0.003 * hostRate));
                const float* chans[2] = { source->getReadPointer (0),
                                          (source->getNumChannels() >= 2)
                                              ? source->getReadPointer (1)
                                              : source->getReadPointer (0) };
                const int nch = juce::jmin (2, source->getNumChannels());
                startIdx = snapIndexToZeroCrossing (chans, nch, startIdx,
                                                    0, srcSamples - 2, maxSearch);
                endIdx   = snapIndexToZeroCrossing (chans, nch, endIdx,
                                                    startIdx + 1, srcSamples - 1, maxSearch);
            }
        }
        else
        {
            startIdx = 0;
            endIdx   = srcSamples;
        }

        // Reverse playback walks from just inside the upper bound back toward startIdx.
        readPosition = cfg.reverse ? static_cast<double> (endIdx - 1)
                                   : static_cast<double> (startIdx);

        // Loop bounds, clamped to fit inside the playback window. If the user's
        // loop region collapses (start >= end), fall back to looping the whole
        // window so we never end up with a zero-width loop.
        loopMode = cfg.loopMode;
        exitLoopOnRelease = cfg.exitLoopOnRelease;
        if (loopMode != LoopMode::Off && endIdx > startIdx + 1)
        {
            const float ls = juce::jlimit (0.0f, 1.0f, cfg.loopStartNorm);
            const float le = juce::jlimit (0.0f, 1.0f, cfg.loopEndNorm);
            const auto windowFloat = static_cast<float> (srcSamples - 1);
            int candidateStart = static_cast<int> (ls * windowFloat);
            int candidateEnd   = static_cast<int> (le * windowFloat);

            loopStartIdx = juce::jlimit (startIdx, endIdx - 2, candidateStart);
            loopEndIdx   = juce::jlimit (loopStartIdx + 1, endIdx - 1, candidateEnd);
        }
        else
        {
            loopMode     = LoopMode::Off;
            loopStartIdx = startIdx;
            loopEndIdx   = endIdx;
        }

        // Equal-power pan. -3 dB in the centre — standard pro-audio convention.
        const float pan   = juce::jlimit (-1.0f, 1.0f, cfg.pan);
        const float angle = (pan + 1.0f) * juce::MathConstants<float>::pi * 0.25f;
        gainL = cfg.gainLin * std::cos (angle);
        gainR = cfg.gainLin * std::sin (angle);
        baseGainLin = cfg.gainLin;   // kept for per-sample LFO volume/pan recompute
        basePan     = pan;

        // Snap the ramps to the trigger values — a new voice must start at its
        // own level, never slide up from whatever the previous voice left.
        smoothedGain.setCurrentAndTargetValue (cfg.gainLin);
        smoothedPan .setCurrentAndTargetValue (pan);
        lastSmoothedGain = cfg.gainLin;
        lastSmoothedPan  = pan;

        // Remember this hit's velocity offsets so live pushes can re-apply them.
        hitGainScale        = (cfg.hitGainScale        > 0.0f) ? cfg.hitGainScale        : 1.0f;
        hitCutoffMultiplier = (cfg.hitCutoffMultiplier > 0.0f) ? cfg.hitCutoffMultiplier : 1.0f;

        envelope.setParameters (cfg.adsr, cfg.holdSeconds);
        envelope.reset();
        envelope.noteOn();

        // Filter envelope. Gated on a non-zero amount so the common case pays
        // nothing per sample.
        filterEnvOctaves = cfg.filterEnvOctaves;
        filterEnvActive  = (cfg.filterMode != FilterMode::Off)
                        && (std::abs (filterEnvOctaves) > 0.0001f);
        filterEnv.setParameters (cfg.filterEnvAdsr, cfg.filterEnvHoldSeconds);
        filterEnv.reset();
        if (filterEnvActive)
            filterEnv.noteOn();

        // Stereo shaping. Skip the whole path when width is unity and the
        // mono-below crossover is off.
        stereoWidth   = juce::jlimit (0.0f, 2.0f, cfg.stereoWidth);
        monoBelowHz   = juce::jmax (0.0f, cfg.monoBelowHz);
        stereoShaping = (std::abs (stereoWidth - 1.0f) > 0.001f) || (monoBelowHz > 0.0f);
        monoLpStateL  = 0.0f;
        monoLpStateR  = 0.0f;
        // One-pole low-pass coefficient for the crossover corner.
        monoLpCoeff   = (monoBelowHz > 0.0f && hostRate > 0.0)
                          ? static_cast<float> (1.0 - std::exp (-2.0 * juce::MathConstants<double>::pi
                                                                * monoBelowHz / hostRate))
                          : 0.0f;

        padGate                    = cfg.padGate;

        // Configure per-voice filter. Reset clears state so retrigger does not
        // bleed the previous note's tail through the filter.
        filterMode    = cfg.filterMode;
        baseCutoffHz  = cfg.filterCutoffHz;
        smoothedCutoff.setCurrentAndTargetValue (cfg.filterCutoffHz);
        lastCutoffSet   = -1.0f;   // force the first setCutoffFrequency below
        currentResonance = juce::jlimit (0.1f, 10.0f, cfg.filterResonance);
        if (filterMode != FilterMode::Off)
        {
            using SVF = juce::dsp::StateVariableTPTFilter<float>;
            switch (filterMode)
            {
                case FilterMode::LowPass:  filter.setType (SVF::Type::lowpass);  break;
                case FilterMode::HighPass: filter.setType (SVF::Type::highpass); break;
                case FilterMode::BandPass: filter.setType (SVF::Type::bandpass); break;
                case FilterMode::LadderLowPass:  ladder.setType (LadderFilter::Type::LowPass);  break;
                case FilterMode::LadderHighPass: ladder.setType (LadderFilter::Type::HighPass); break;
                case FilterMode::Off:                                             break;
            }
            ladderActive = isLadderMode (filterMode);
            setFilterDrive (cfg.filterDrive);
            updateFilterCutoff();
            filter.setResonance (currentResonance);
            ladder.setResonanceFromQ (currentResonance);
            filter.reset();
            ladder.reset();
        }
        else
        {
            ladderActive = false;
        }

        // Pitch envelope. Starts at 2^(amount/12) and lerps in ratio-space back
        // to 1.0 over the decay time. Zero amount or time leaves it at unity.
        if (cfg.pitchEnvSemitones != 0.0f && cfg.pitchEnvTimeMs > 0.0f)
        {
            pitchEnvScale             = std::pow (2.0,
                                                  static_cast<double> (cfg.pitchEnvSemitones) / 12.0);
            pitchEnvRemainingSamples  = juce::jmax (1, juce::roundToInt (
                                                        static_cast<double> (cfg.pitchEnvTimeMs)
                                                        * 0.001 * hostRate));
            pitchEnvIncrement         = (1.0 - pitchEnvScale)
                                          / static_cast<double> (pitchEnvRemainingSamples);
        }
        else
        {
            pitchEnvScale            = 1.0;
            pitchEnvRemainingSamples = 0;
            pitchEnvIncrement        = 0.0;
        }

        updatePitchRatio();

        // Per-pad LFO. Precompute the phase increment; gate the whole path on
        // a live destination + non-zero depth so the no-LFO case is cheap.
        lfoShape    = cfg.lfoShape;
        lfoDest     = cfg.lfoDest;
        lfoDepth    = juce::jlimit (0.0f, 1.0f, cfg.lfoDepth);
        lfoPhase    = 0.0;
        lfoPhaseInc = (hostRate > 0.0) ? (static_cast<double> (cfg.lfoRateHz) / hostRate) : 0.0;

        lfo2Shape    = cfg.lfo2Shape;
        lfo2Dest     = cfg.lfo2Dest;
        lfo2Depth    = juce::jlimit (0.0f, 1.0f, cfg.lfo2Depth);
        lfo2Phase    = 0.0;
        lfo2PhaseInc = (hostRate > 0.0) ? (static_cast<double> (cfg.lfo2RateHz) / hostRate) : 0.0;

        modWheelDest   = cfg.modWheelDest;
        modWheelAmount = juce::jlimit (-1.0f, 1.0f, cfg.modWheelAmount);
        smoothedModWheel.setCurrentAndTargetValue (juce::jlimit (0.0f, 1.0f, cfg.modWheel));
        updateModActive();

        // Saturation / bit-crush character chain.
        satMode          = cfg.satMode;
        satAmount        = juce::jlimit (0.0f, 1.0f, cfg.satAmount);
        bitDepth         = cfg.bitDepth;
        downsampleFactor = juce::jmax (1, cfg.downsampleFactor);
        crushCounter     = 0;
        crushHoldL       = 0.0f;
        crushHoldR       = 0.0f;
        characterActive  = (satAmount > 0.0f) || (bitDepth < 16) || (downsampleFactor > 1);

        // Edge fades + loop crossfade, converted to samples and clamped so they
        // can't exceed the available window / loop span.
        const int windowLen = juce::jmax (0, endIdx - startIdx);
        fadeInSamples  = juce::jlimit (0, windowLen,
                                       juce::roundToInt (cfg.fadeInMs  * 0.001f * static_cast<float> (hostRate)));
        fadeOutSamples = juce::jlimit (0, windowLen,
                                       juce::roundToInt (cfg.fadeOutMs * 0.001f * static_cast<float> (hostRate)));
        if (loopMode == LoopMode::Forward)
        {
            const int loopSpan = juce::jmax (0, loopEndIdx - loopStartIdx);
            loopXfadeSamples = juce::jlimit (0, loopSpan,
                                             juce::roundToInt (cfg.loopXfadeMs * 0.001f * static_cast<float> (hostRate)));
        }
        else
        {
            loopXfadeSamples = 0;
        }

        active = (source != nullptr) && ! source->isEmpty() && endIdx > startIdx;
    }

    float Voice::getPlayFraction() const noexcept
    {
        const int n = source != nullptr ? source->getNumSamples() : 0;
        return n > 0 ? juce::jlimit (0.0f, 1.0f, static_cast<float> (readPosition / n)) : 0.0f;
    }

    void Voice::release() noexcept
    {
        // Leave the loop and play on through the rest of the window, in the
        // direction the hit was played (a ping-pong loop may be heading
        // backwards at this moment).
        if (exitLoopOnRelease && loopMode != LoopMode::Off && active)
        {
            loopMode = LoopMode::Off;
            if (direction != baseDirection)
            {
                direction = baseDirection;
                updatePitchRatio();
            }
        }

        envelope.noteOff();
        filterEnv.noteOff();   // both envelopes release together
    }

    void Voice::setPitchBendSemitones (float semitones) noexcept
    {
        pitchBendSemitones = semitones;
        pitchBendScale     = std::pow (2.0, static_cast<double> (semitones) / 12.0);
        updatePitchRatio();
    }

    void Voice::setLiveParams (const VoiceLiveParams& live) noexcept
    {
        if (! active)
            return;

        // Re-apply this voice's own per-hit velocity offsets on top of the
        // pad's base values, so a live push tracks the knob without flattening
        // the velocity response the hit was triggered with.
        smoothedGain  .setTargetValue (live.gainLin * hitGainScale);
        smoothedPan   .setTargetValue (juce::jlimit (-1.0f, 1.0f, live.pan));
        smoothedCutoff.setTargetValue (live.filterCutoffHz * hitCutoffMultiplier);

        // Resonance changes filter coefficients directly; only touch it when it
        // actually moved, since setResonance recomputes coefficients.
        const float res = juce::jlimit (0.1f, 10.0f, live.filterResonance);
        if (res != currentResonance)
        {
            currentResonance = res;
            if (filterMode != FilterMode::Off)
            {
                filter.setResonance (res);
                ladder.setResonanceFromQ (res);
            }
        }
        if (live.filterDrive != filterDrive && filterMode != FilterMode::Off)
            setFilterDrive (live.filterDrive);

        // Pitch moves a sounding note too, so a held 808 or a long loop can
        // be tuned by ear. Only the change since the hit counts: the note
        // interval, velocity and glide that went into the start stay as
        // they were.
        if (live.pitchSemitones != livePitchNow)
        {
            livePitchNow   = live.pitchSemitones;
            livePitchScale = std::exp2 ((double) (livePitchNow - livePitchBase) / 12.0);
            updatePitchRatio();
        }

        // Saturation amount and LFO rate/depth are continuous and cheap; a step
        // change in them is not audible as a click, so no ramp is needed.
        satAmount       = juce::jlimit (0.0f, 1.0f, live.satAmount);
        characterActive = (satAmount > 0.0f) || (bitDepth < 16) || (downsampleFactor > 1);

        lfoDepth    = juce::jlimit (0.0f, 1.0f, live.lfoDepth);
        lfoPhaseInc = (hostRate > 0.0) ? (static_cast<double> (live.lfoRateHz) / hostRate) : 0.0;

        lfo2Depth      = juce::jlimit (0.0f, 1.0f, live.lfo2Depth);
        lfo2PhaseInc   = (hostRate > 0.0) ? (static_cast<double> (live.lfo2RateHz) / hostRate) : 0.0;
        modWheelAmount = juce::jlimit (-1.0f, 1.0f, live.modWheelAmount);
        updateModActive();

        // Filter-envelope depth is live; its ADSR shape stays trigger-time,
        // like the amp envelope.
        filterEnvOctaves = live.filterEnvOctaves;
        filterEnvActive  = (filterMode != FilterMode::Off)
                        && (std::abs (filterEnvOctaves) > 0.0001f);

        stereoWidth   = juce::jlimit (0.0f, 2.0f, live.stereoWidth);
        monoBelowHz   = juce::jmax (0.0f, live.monoBelowHz);
        stereoShaping = (std::abs (stereoWidth - 1.0f) > 0.001f) || (monoBelowHz > 0.0f);
        monoLpCoeff   = (monoBelowHz > 0.0f && hostRate > 0.0)
                          ? static_cast<float> (1.0 - std::exp (-2.0 * juce::MathConstants<double>::pi
                                                                * monoBelowHz / hostRate))
                          : 0.0f;
    }

    void Voice::setModWheel (float value) noexcept
    {
        smoothedModWheel.setTargetValue (juce::jlimit (0.0f, 1.0f, value));
    }

    void Voice::updateModActive() noexcept
    {
        // The wheel can bring an LFO in from zero depth, so an LFO counts as
        // live whenever the wheel is routed to its depth, not only when its
        // own depth is above zero.
        const bool wheelLive = modWheelDest != ModDest::Off && std::abs (modWheelAmount) > 0.0f;
        const bool lfo1Live  = lfoDest  != LfoDest::Off && lfoPhaseInc  > 0.0
                            && (lfoDepth  > 0.0f || (wheelLive && modWheelDest == ModDest::Lfo1Depth));
        const bool lfo2Live  = lfo2Dest != LfoDest::Off && lfo2PhaseInc > 0.0
                            && (lfo2Depth > 0.0f || (wheelLive && modWheelDest == ModDest::Lfo2Depth));
        modActive = lfo1Live || lfo2Live || wheelLive;
    }

    void Voice::updatePitchRatio() noexcept
    {
        pitchRatio = basePitchRatio * pitchBendScale * glideScale * pitchEnvScale * livePitchScale * direction;
    }

    void Voice::updateFilterCutoff() noexcept
    {
        const float nyquist = static_cast<float> (hostRate * 0.5);
        const float target  = baseCutoffHz;
        lastCutoffSet = target;   // keep the render loop's change detector in sync
        setFilterCutoffHz (juce::jlimit (20.0f, nyquist - 1.0f, target));
    }

    void Voice::setFilterCutoffHz (float hz) noexcept
    {
        // Only the filter in use pays for new coefficients.
        if (ladderActive) ladder.setCutoff (hz);
        else              filter.setCutoffFrequency (hz);
    }

    void Voice::setFilterDrive (float amount) noexcept
    {
        filterDrive = juce::jlimit (0.0f, 1.0f, amount);
        driveLin    = std::pow (10.0f, filterDrive * 24.0f / 20.0f);
        driveMakeup = 1.0f / std::sqrt (driveLin);
        ladder.setDrive (filterDrive);
    }

    void Voice::stop() noexcept
    {
        envelope.reset();
        active = false;
        source.reset();
        killFadeTotal = 0;
        killFadeLeft  = 0;
    }

    void Voice::fadeOut (int samples) noexcept
    {
        if (! active)
            return;
        samples = juce::jmax (1, samples);
        if (killFadeTotal > 0 && killFadeLeft <= samples)
            return;   // already fading, and sooner
        // Start the ramp from the gain the voice has now, so shortening a
        // fade never jumps up.
        const float now = killFadeTotal > 0 ? (float) killFadeLeft / (float) killFadeTotal : 1.0f;
        killFadeTotal = juce::jmax (1, (int) std::lround (samples / juce::jmax (1.0e-3f, now)));
        killFadeLeft  = samples;
    }

    void Voice::renderAdding (juce::AudioBuffer<float>& output, int startSample, int numSamples)
    {
        if (! active || source == nullptr)
            return;

        jassert (output.getNumChannels() >= 2);

        const int    srcChannels = source->getNumChannels();
        const float* srcL = source->getReadPointer (0);
        const float* srcR = (srcChannels >= 2) ? source->getReadPointer (1) : srcL;

        // 4-point Catmull-Rom cubic Hermite.
        auto hermite = [] (float frac, float y0, float y1, float y2, float y3)
        {
            const float a = -0.5f * y0 + 1.5f * y1 - 1.5f * y2 + 0.5f * y3;
            const float b =         y0 - 2.5f * y1 + 2.0f * y2 - 0.5f * y3;
            const float c = -0.5f * y0                          + 0.5f * y2;
            const float d =                    y1;
            return ((a * frac + b) * frac + c) * frac + d;
        };

        const auto& banks = sincBanks();

        // Band-limited read for a voice moving faster than kSincMinSpeed
        // source samples per output sample. The bank's cutoff follows the
        // speed, which is what keeps everything below the new Nyquist. Taps
        // outside the playback window repeat the edge sample, as the cubic
        // path does.
        auto readBandLimited = [&] (double pos, float speed, float& oL, float& oR)
        {
            const auto& bank   = banks.forSpeed (speed);
            const int   centre = static_cast<int> (std::floor (pos));
            const int   first  = centre - bank.half + 1;

            const float pf = static_cast<float> (pos - centre) * static_cast<float> (kSincPhases);
            const int   p0 = juce::jlimit (0, kSincPhases - 1, static_cast<int> (pf));
            const float t  = pf - static_cast<float> (p0);
            const float* a = bank.coeffs.data() + (std::size_t) (p0 * bank.taps);
            const float* b = a + bank.taps;

            float accL = 0.0f, accR = 0.0f;
            if (first >= startIdx && first + bank.taps <= endIdx)
            {
                // Four independent partial sums per channel so the loop
                // pipelines instead of waiting on one accumulator.
                const float* l = srcL + first;
                const float* r = srcR + first;
                float l0 = 0.0f, l1 = 0.0f, l2 = 0.0f, l3 = 0.0f;
                float r0 = 0.0f, r1 = 0.0f, r2 = 0.0f, r3 = 0.0f;
                int k = 0;
                for (; k + 4 <= bank.taps; k += 4)
                {
                    const float w0 = a[k]     + t * (b[k]     - a[k]);
                    const float w1 = a[k + 1] + t * (b[k + 1] - a[k + 1]);
                    const float w2 = a[k + 2] + t * (b[k + 2] - a[k + 2]);
                    const float w3 = a[k + 3] + t * (b[k + 3] - a[k + 3]);
                    l0 += w0 * l[k]; l1 += w1 * l[k + 1]; l2 += w2 * l[k + 2]; l3 += w3 * l[k + 3];
                    r0 += w0 * r[k]; r1 += w1 * r[k + 1]; r2 += w2 * r[k + 2]; r3 += w3 * r[k + 3];
                }
                for (; k < bank.taps; ++k)
                {
                    const float w = a[k] + t * (b[k] - a[k]);
                    l0 += w * l[k];
                    r0 += w * r[k];
                }
                accL = (l0 + l1) + (l2 + l3);
                accR = (r0 + r1) + (r2 + r3);
            }
            else
            {
                for (int k = 0; k < bank.taps; ++k)
                {
                    const float w  = a[k] + t * (b[k] - a[k]);
                    const int   at = juce::jlimit (startIdx, endIdx - 1, first + k);
                    accL += w * srcL[at];
                    accR += w * srcR[at];
                }
            }
            oL = accL;
            oR = accR;
        };

        // Interpolated read at an arbitrary position. Neighbour indices are
        // clamped against the playback window so the interpolator never reads
        // outside [startIdx, endIdx). Used for the main read and for the
        // loop-crossfade partner read. `speed` is source samples per output
        // sample.
        auto readAt = [&] (double pos, float speed, float& oL, float& oR)
        {
            if (speed > kSincMinSpeed)
            {
                readBandLimited (pos, speed, oL, oR);
                return;
            }

            int i0 = juce::jlimit (startIdx, endIdx - 1, static_cast<int> (std::floor (pos)));
            const float fr  = juce::jlimit (0.0f, 1.0f, static_cast<float> (pos - i0));
            const int   im1 = (i0 > startIdx)     ? i0 - 1 : i0;
            const int   ip1 = (i0 + 1 < endIdx)   ? i0 + 1 : i0;
            const int   ip2 = (i0 + 2 < endIdx)   ? i0 + 2 : ip1;
            oL = hermite (fr, srcL[im1], srcL[i0], srcL[ip1], srcL[ip2]);
            oR = hermite (fr, srcR[im1], srcR[i0], srcR[ip1], srcR[ip2]);
        };

        for (int i = 0; i < numSamples; ++i)
        {
            // Apply loop wrap/bounce BEFORE the bounds check so the voice
            // doesn't deactivate when readPosition naturally crosses a loop
            // boundary. Only the sample-window bounds [startIdx, endIdx) can
            // kill the voice on their own.
            if (loopMode != LoopMode::Off)
            {
                const double loopSpan = static_cast<double> (loopEndIdx - loopStartIdx);

                if (loopMode == LoopMode::Forward)
                {
                    while (readPosition >= loopEndIdx)        readPosition -= loopSpan;
                    while (readPosition <  loopStartIdx)      readPosition += loopSpan;
                }
                else // PingPong
                {
                    // Reflect at upper bound: overshoot beyond (loopEndIdx-1)
                    // bounces back, and direction flips. Flipping `direction`
                    // (rather than pitchRatio directly) keeps the bend offset
                    // safe across the reversal — a live setPitchBendSemitones
                    // re-derives pitchRatio from the *current* direction.
                    if (readPosition >= loopEndIdx - 1)
                    {
                        const double over = readPosition - (loopEndIdx - 1);
                        readPosition = (loopEndIdx - 1) - over;
                        direction    = -direction;
                        updatePitchRatio();
                    }
                    else if (readPosition < loopStartIdx)
                    {
                        const double under = loopStartIdx - readPosition;
                        readPosition = loopStartIdx + under;
                        direction    = -direction;
                        updatePitchRatio();
                    }
                }
            }

            // Floor toward -infinity so reverse playback (readPosition crossing
            // into negatives) is detected by the lower-bound check below.
            const auto idx = static_cast<int> (std::floor (readPosition));

            // idx must be in [startIdx, endIdx). endIdx is clamped at start() so
            // that idx+1 is always in the underlying sample buffer.
            if (idx < startIdx || idx >= endIdx)
            {
                active = false;
                envelope.reset();
                source.reset();
                break;
            }

            // Modulation: both LFOs and the mod wheel, summed per destination.
            // Each source is in [-1, 1] after its depth or amount; the
            // destination sets the full-scale range (pitch ±1 octave, cutoff
            // ±4 octaves, volume to silence, pan full width).
            float modPitchOct = 0.0f, modCutoffOct = 0.0f, modVolume = 0.0f, modPan = 0.0f;
            if (modActive)
            {
                const float wheel = smoothedModWheel.getNextValue() * modWheelAmount;

                auto route = [&] (int dest, float v) noexcept
                {
                    switch (dest)
                    {
                        case 1: modPitchOct  += v;        break;   // Pitch
                        case 2: modCutoffOct += v * 4.0f; break;   // Cutoff
                        case 3: modVolume    += v;        break;   // Volume
                        case 4: modPan       += v;        break;   // Pan
                        default: break;
                    }
                };

                if (lfoDest != LfoDest::Off)
                {
                    const float depth = juce::jlimit (0.0f, 1.0f, lfoDepth
                                          + (modWheelDest == ModDest::Lfo1Depth ? wheel : 0.0f));
                    route (static_cast<int> (lfoDest), lfoValue (lfoShape, lfoPhase) * depth);
                    lfoPhase += lfoPhaseInc;
                    if (lfoPhase >= 1.0) lfoPhase -= 1.0;
                }

                if (lfo2Dest != LfoDest::Off)
                {
                    const float depth = juce::jlimit (0.0f, 1.0f, lfo2Depth
                                          + (modWheelDest == ModDest::Lfo2Depth ? wheel : 0.0f));
                    route (static_cast<int> (lfo2Dest), lfoValue (lfo2Shape, lfo2Phase) * depth);
                    lfo2Phase += lfo2PhaseInc;
                    if (lfo2Phase >= 1.0) lfo2Phase -= 1.0;
                }

                // ModDest's direct targets share LfoDest's numbering.
                if (modWheelDest != ModDest::Off && modWheelDest != ModDest::Lfo1Depth
                    && modWheelDest != ModDest::Lfo2Depth)
                    route (static_cast<int> (modWheelDest), wheel);
            }

            // This sample's read increment. pitchRatio already carries base
            // pitch, bend, glide, pitch-env and direction; modulation scales
            // it on top. Worked out before the read because the read's
            // anti-aliasing depends on how fast it moves.
            double inc = pitchRatio;
            if (modPitchOct != 0.0f)
                inc *= std::pow (2.0, static_cast<double> (modPitchOct));
            const float speed = static_cast<float> (std::abs (inc));

            // Advance the parameter ramps. Gain and pan share a derived
            // equal-power computation, so only pay for the trig when one of
            // them actually moved — for a static voice this is two compares.
            {
                const float gv = smoothedGain.getNextValue();
                const float pv = smoothedPan .getNextValue();
                if (gv != lastSmoothedGain || pv != lastSmoothedPan)
                {
                    lastSmoothedGain = gv;
                    lastSmoothedPan  = pv;
                    baseGainLin      = gv;
                    basePan          = pv;
                    const float ang  = (pv + 1.0f) * juce::MathConstants<float>::pi * 0.25f;
                    gainL = gv * std::cos (ang);
                    gainR = gv * std::sin (ang);
                }
                baseCutoffHz = smoothedCutoff.getNextValue();
            }

            float sL, sR;
            readAt (readPosition, speed, sL, sR);

            // Forward-loop crossfade: as the read nears the loop end, blend in
            // the sample one loop-span earlier (the point it will wrap to) so
            // the seam is inaudible.
            if (loopMode == LoopMode::Forward && loopXfadeSamples > 0)
            {
                const double xfadeStart = static_cast<double> (loopEndIdx - loopXfadeSamples);
                if (readPosition > xfadeStart)
                {
                    const float t = juce::jlimit (0.0f, 1.0f,
                        static_cast<float> ((readPosition - xfadeStart)
                                            / static_cast<double> (loopXfadeSamples)));
                    float hL, hR;
                    readAt (readPosition - static_cast<double> (loopEndIdx - loopStartIdx), speed, hL, hR);
                    sL = sL * (1.0f - t) + hL * t;
                    sR = sR * (1.0f - t) + hR * t;
                }
            }

            // Filter, with cutoff optionally swept by the LFO (±4 octaves at
            // full depth).
            if (filterMode != FilterMode::Off)
            {
                // Filter envelope contributes a multiplicative octave shift on
                // top of everything else. Advancing it here (rather than with
                // the amp envelope) keeps it aligned with the sample it affects.
                float envMult = 1.0f;
                if (filterEnvActive)
                    envMult = std::pow (2.0f, filterEnv.getNextSample() * filterEnvOctaves);

                if (modCutoffOct != 0.0f)
                {
                    const float nyquist = static_cast<float> (hostRate * 0.5);
                    const float swept   = baseCutoffHz * envMult
                                          * std::pow (2.0f, modCutoffOct);
                    setFilterCutoffHz (juce::jlimit (20.0f, nyquist - 1.0f, swept));
                }
                else
                {
                    // Live / smoothed cutoff. setCutoffFrequency recomputes
                    // coefficients, so only call it when the value moved —
                    // a static voice pays one float compare per sample.
                    const float target = baseCutoffHz * envMult;
                    if (target != lastCutoffSet)
                    {
                        lastCutoffSet = target;
                        const float nyquist = static_cast<float> (hostRate * 0.5);
                        setFilterCutoffHz (juce::jlimit (20.0f, nyquist - 1.0f, target));
                    }
                }
                if (ladderActive)
                {
                    sL = ladder.processSample (0, sL);
                    sR = ladder.processSample (1, sR);
                }
                else
                {
                    // Drive into the state-variable filter; skipped at 0 so
                    // the clean path is exactly what it always was.
                    if (filterDrive > 0.0f)
                    {
                        sL = std::tanh (sL * driveLin) * driveMakeup;
                        sR = std::tanh (sR * driveLin) * driveMakeup;
                    }
                    sL = filter.processSample (0, sL);
                    sR = filter.processSample (1, sR);
                }
            }

            // Character chain: saturation -> sample-rate reduction -> bit depth.
            if (characterActive)
            {
                if (satAmount > 0.0f)
                {
                    sL = applySaturation (sL, satMode, satAmount);
                    sR = applySaturation (sR, satMode, satAmount);
                }
                if (downsampleFactor > 1)
                {
                    if (crushCounter <= 0)
                    {
                        crushHoldL   = sL;
                        crushHoldR   = sR;
                        crushCounter = downsampleFactor;
                    }
                    sL = crushHoldL;
                    sR = crushHoldR;
                    --crushCounter;
                }
                if (bitDepth < 16)
                {
                    sL = applyBitDepthReduction (sL, bitDepth);
                    sR = applyBitDepthReduction (sR, bitDepth);
                }
            }

            // Gains — modulated pan (auto-pan) and volume (tremolo), each
            // recomputed only when something is routed to it.
            float gL = gainL, gR = gainR;
            if (modPan != 0.0f)
            {
                const float p   = juce::jlimit (-1.0f, 1.0f, basePan + modPan);
                const float ang = (p + 1.0f) * juce::MathConstants<float>::pi * 0.25f;
                gL = baseGainLin * std::cos (ang);
                gR = baseGainLin * std::sin (ang);
            }
            if (modVolume != 0.0f)
            {
                const float vol = juce::jmax (0.0f, 1.0f + modVolume);
                gL *= vol;
                gR *= vol;
            }

            // Edge fades. Applied at the two physical window boundaries (by
            // absolute position) so both forward and reverse playback get a
            // click-free entry and exit.
            float fade = 1.0f;
            if (fadeInSamples > 0)
            {
                const int fromStart = idx - startIdx;
                if (fromStart < fadeInSamples)
                    fade *= static_cast<float> (fromStart) / static_cast<float> (fadeInSamples);
            }
            if (fadeOutSamples > 0)
            {
                const int toEnd = endIdx - idx;
                if (toEnd <= fadeOutSamples)
                    fade *= juce::jlimit (0.0f, 1.0f,
                                          static_cast<float> (toEnd) / static_cast<float> (fadeOutSamples));
            }

            const float env    = envelope.getNextSample();
            const float gate   = padGate;

            float outL = sL * env * gL * gate * fade;
            float outR = sR * env * gR * gate * fade;

            // Stereo shaping, applied last so it sees the finished signal.
            if (stereoShaping)
            {
                // Mono-below crossover: split off the low band with a one-pole
                // low-pass, sum it to mono, and put it back. Keeps bass and
                // 808s centred and phase-coherent without touching the top.
                if (monoLpCoeff > 0.0f)
                {
                    monoLpStateL += monoLpCoeff * (outL - monoLpStateL);
                    monoLpStateR += monoLpCoeff * (outR - monoLpStateR);

                    const float lowMono = 0.5f * (monoLpStateL + monoLpStateR);
                    outL = (outL - monoLpStateL) + lowMono;
                    outR = (outR - monoLpStateR) + lowMono;
                }

                // M/S width. 0 collapses to mono, 1 is unchanged, 2 doubles
                // the side signal.
                if (std::abs (stereoWidth - 1.0f) > 0.001f)
                {
                    const float mid  = 0.5f * (outL + outR);
                    const float side = 0.5f * (outL - outR) * stereoWidth;
                    outL = mid + side;
                    outR = mid - side;
                }
            }

            if (killFadeTotal > 0)
            {
                const float g = (float) killFadeLeft / (float) killFadeTotal;
                outL *= g;
                outR *= g;
            }

            output.addSample (0, startSample + i, outL);
            output.addSample (1, startSample + i, outR);

            readPosition += inc;

            // Pitch-env and glide decays both feed pitchRatio; recompute once.
            bool pitchChanged = false;
            if (pitchEnvRemainingSamples > 0)
            {
                pitchEnvScale += pitchEnvIncrement;
                --pitchEnvRemainingSamples;
                if (pitchEnvRemainingSamples == 0)
                {
                    pitchEnvScale     = 1.0;
                    pitchEnvIncrement = 0.0;
                }
                pitchChanged = true;
            }
            if (glideRemainingSamples > 0)
            {
                glideSemitones += glideSemitoneStep;
                --glideRemainingSamples;
                if (glideRemainingSamples == 0)
                {
                    glideSemitones    = 0.0;
                    glideSemitoneStep = 0.0;
                    glideScale        = 1.0;
                }
                else
                {
                    glideScale = std::pow (2.0, glideSemitones / 12.0);
                }
                pitchChanged = true;
            }
            if (pitchChanged)
                updatePitchRatio();

            if (! envelope.isActive() || (killFadeTotal > 0 && --killFadeLeft <= 0))
            {
                active = false;
                source.reset();
                killFadeTotal = 0;
                killFadeLeft  = 0;
                break;
            }
        }
    }
}
