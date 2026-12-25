#pragma once
// Autogain: bringt die Spitze eines Lieds auf -1 dB. Laute werden abgesenkt, leise angehoben (hoechstens +18 dB).
#include <algorithm>
#include <cmath>
#include <cstddef>

// samples: interleaved float (L,R,L,R ...), Vollaussteuerung = 1.0
// Spitze inklusive geschaetzter Werte zwischen den Samples (4-fach, Catmull-Rom; Naeherung an True Peak)
inline float spitzenPegel (const float* samples, std::size_t frames, int channels)
{
    float peak = 0.0f;
    for (int c = 0; c < channels; ++c)
    {
        auto at = [&] (std::size_t i) { return samples[i * (std::size_t) channels + (std::size_t) c]; };
        for (std::size_t i = 0; i < frames; ++i)
        {
            const float p1 = at (i);
            const float p0 = i > 0 ? at (i - 1) : p1;
            const float p2 = i + 1 < frames ? at (i + 1) : p1;
            const float p3 = i + 2 < frames ? at (i + 2) : p2;
            peak = std::max (peak, std::fabs (p1));
            for (float t : { 0.25f, 0.5f, 0.75f })
            {
                const float v = p1 + 0.5f * t * (p2 - p0 + t * (2.0f * p0 - 5.0f * p1 + 4.0f * p2 - p3 + t * (3.0f * (p1 - p2) + p3 - p0)));
                peak = std::max (peak, std::fabs (v));
            }
        }
    }
    return peak;
}

inline float autoGain (const float* samples, std::size_t frames, int channels, float grenzeDb = -1.0f, float maxAnhebungDb = 18.0f)
{
    const float grenze = std::pow (10.0f, grenzeDb / 20.0f);
    const float peak = spitzenPegel (samples, frames, channels);
    if (peak < 0.001f) return 1.0f;   // unter -60 dB: Stille, kein Rauschen hochziehen
    return std::min (grenze / peak, std::pow (10.0f, maxAnhebungDb / 20.0f));
}

inline void gainAnwenden (float* samples, std::size_t frames, int channels, float gain)
{
    for (std::size_t i = 0, n = frames * (std::size_t) channels; i < n; ++i)
        samples[i] *= gain;
}
