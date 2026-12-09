#pragma once

namespace asampler
{
    // Per-pad filter mode. Order matters: AudioParameterChoice serializes the
    // value as an integer index, so any reordering would silently corrupt
    // saved state. Append-only.
    enum class FilterMode : int
    {
        Off      = 0,
        LowPass  = 1,
        HighPass = 2,
        BandPass = 3,
        LadderLowPass  = 4,   // 24 dB/octave transistor ladder
        LadderHighPass = 5
    };

    inline bool isLadderMode (FilterMode m) noexcept
    {
        return m == FilterMode::LadderLowPass || m == FilterMode::LadderHighPass;
    }
}
