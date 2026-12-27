#pragma once

#include "Shaper.h"
#include <cstring>

// Short ways to write down curves, for the shapes and presets that come with the shaper
namespace deadbeat::shapes
{
    using Point = ShaperWave::Point;

    // Smooth shapes from soft points, and steps from a list of heights
    inline ShaperWave make (std::vector<Point> points)
    {
        ShaperWave w;
        w.points = std::move (points);
        return w;
    }

    inline ShaperWave steps (const std::vector<float>& heights)
    {
        std::vector<Point> points;
        const auto count = (float) heights.size();
        for (size_t i = 0; i < heights.size(); ++i)
        {
            points.push_back ({ (float) i / count, heights[i] });
            points.push_back ({ (float) (i + 1) / count, heights[i] });
        }
        return make (points);
    }

    // On for part of each step, like a gate
    inline ShaperWave gate (const char* pattern, float open = 0.6f, float high = 1.0f, float low = 0.0f)
    {
        std::vector<Point> points { { 0.0f, low } };
        const auto count = (float) std::strlen (pattern);
        for (int i = 0; pattern[i] != 0; ++i)
            if (pattern[i] != '.')
            {
                const auto from = (float) i / count, to = ((float) i + (pattern[i] == 'X' ? 1.0f : open)) / count;
                for (const auto& p : { Point { from, low }, { from, high }, { to, high }, { to, low } })
                    points.push_back (p);
            }
        points.push_back ({ 1.0f, low });
        return make (points);
    }

    inline ShaperWave flat (float height)                     { return make ({ { 0.0f, height }, { 1.0f, height } }); }
    inline ShaperWave line (float from, float to, float bend = 0.0f)    { return make ({ { 0.0f, from, bend }, { 1.0f, to } }); }
    inline ShaperWave swell (float low, float high)           { return make ({ { 0.0f, low, 0.0f, true }, { 0.5f, high, 0.0f, true }, { 1.0f, low, 0.0f, true } }); }

} // namespace deadbeat::shapes
