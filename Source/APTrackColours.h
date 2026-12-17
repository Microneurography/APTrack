/*
    ------------------------------------------------------------------

    This file is part of APTrack, a plugin for the Open-Ephys Gui

    Copyright (C) 2019-2023 Eli Lilly and Company, University of Bristol, Open Ephys
    Authors: Aidan Nickerson, Grace Stangroome, Merle Zhang, James O'Sullivan, Manuel Martinez

    ------------------------------------------------------------------

    This program is free software: you can redistribute it and/or modify
    it under the terms of the GNU General Public License as published by
    the Free Software Foundation, either version 3 of the License, or
    (at your option) any later version.

    This program is distributed in the hope that it will be useful,
    but WITHOUT ANY WARRANTY; without even the implied warranty of
    MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
    GNU General Public License for more details.

    You should have received a copy of the GNU General Public License
    along with this program.  If not, see <http://www.gnu.org/licenses/>.

*/

#pragma once

#include <EditorHeaders.h>
#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>

inline juce::Colour getSpikeGroupColour(int index)
{
    static constexpr std::array<uint32_t, 6> kPalette = {
        0xff4fc3f7u,
        0xffffb74du,
        0xff81c784u,
        0xfff06292u,
        0xffba68c8u,
        0xfffff176u
    };
    const int wrapped = ((index % 6) + 6) % 6;
    return juce::Colour(kPalette[static_cast<size_t>(wrapped)]);
}

enum ColorMapId
{
    kWhot = 1,
    kBhot = 2,
    kGrayDark = 3,
    kGrayLight = 4,
    kLines = 5,
    kViridis = 6,
    kInferno = 7,
    kInfernoThreshold = 8
};

namespace aptrack_detail
{
struct RgbStop
{
    uint8_t r;
    uint8_t g;
    uint8_t b;
};

template <size_t N>
inline std::array<juce::Colour, 256> buildLinearColourLut(const std::array<RgbStop, N> &stops)
{
    static_assert(N >= 2, "Colour LUT requires at least two control stops.");
    std::array<juce::Colour, 256> lut{};
    const double segments = static_cast<double>(N - 1);

    for (size_t i = 0; i < 256; ++i)
    {
        const double pos = (static_cast<double>(i) / 255.0) * segments;
        const size_t idx0 = std::min(static_cast<size_t>(pos), N - 2);
        const size_t idx1 = idx0 + 1;
        const double frac = pos - static_cast<double>(idx0);

        auto lerpChannel = [frac](uint8_t a, uint8_t b) -> uint8_t {
            const double val = static_cast<double>(a) + frac * (static_cast<double>(b) - static_cast<double>(a));
            return static_cast<uint8_t>(std::clamp(static_cast<int>(std::lround(val)), 0, 255));
        };

        lut[i] = juce::Colour::fromRGB(
            lerpChannel(stops[idx0].r, stops[idx1].r),
            lerpChannel(stops[idx0].g, stops[idx1].g),
            lerpChannel(stops[idx0].b, stops[idx1].b));
    }
    return lut;
}
} // namespace aptrack_detail

inline const std::array<juce::Colour, 256> &getViridisLut()
{
    static constexpr std::array<aptrack_detail::RgbStop, 8> kStops = {{
        {68, 1, 84},
        {70, 50, 127},
        {54, 92, 141},
        {39, 127, 142},
        {31, 161, 135},
        {74, 193, 109},
        {160, 218, 57},
        {253, 231, 37}
    }};
    static const std::array<juce::Colour, 256> kLut = aptrack_detail::buildLinearColourLut(kStops);
    return kLut;
}

inline const std::array<juce::Colour, 256> &getInfernoLut()
{
    static constexpr std::array<aptrack_detail::RgbStop, 8> kStops = {{
        {0, 0, 4},
        {40, 11, 84},
        {101, 21, 110},
        {159, 42, 99},
        {212, 72, 66},
        {245, 125, 21},
        {250, 193, 39},
        {252, 255, 164}
    }};
    static const std::array<juce::Colour, 256> kLut = aptrack_detail::buildLinearColourLut(kStops);
    return kLut;
}

inline juce::Colour sampleColorMap(int colorMapId, float normalizedLevel, float rawPeak, float detThresh, float highThresh)
{
    const float safeLevel = std::isfinite(normalizedLevel) ? normalizedLevel : 0.0f;
    const float level = std::clamp(safeLevel, 0.0f, 1.0f);
    const size_t lutIndex = static_cast<size_t>(std::clamp(static_cast<int>(std::lround(level * 255.0f)), 0, 255));

    switch (colorMapId)
    {
    case kWhot:
        if (rawPeak > highThresh)
            return juce::Colours::red;
        if (rawPeak > detThresh)
            return juce::Colours::yellowgreen;
        return juce::Colour::fromFloatRGBA(level, level, level, 1.0f);

    case kBhot:
    {
        if (rawPeak > highThresh)
            return juce::Colours::red;
        if (rawPeak > detThresh)
            return juce::Colours::yellowgreen;
        const float inv = 1.0f - level;
        return juce::Colour::fromFloatRGBA(inv, inv, inv, 1.0f);
    }

    case kGrayDark:
        return juce::Colour::fromFloatRGBA(level, level, level, 1.0f);

    case kGrayLight:
    {
        const float inv = 1.0f - level;
        return juce::Colour::fromFloatRGBA(inv, inv, inv, 1.0f);
    }

    case kViridis:
        return getViridisLut()[lutIndex];

    case kInferno:
        return getInfernoLut()[lutIndex];

    case kInfernoThreshold:
        if (rawPeak > highThresh)
            return juce::Colours::red;
        if (rawPeak > detThresh)
            return juce::Colour(0xff00e5ff);
        return getInfernoLut()[lutIndex];

    default:
        return juce::Colour::fromFloatRGBA(level, level, level, 1.0f);
    }
}

inline const std::array<juce::Colour, 256> &getCoolWarmLut()
{
    static constexpr std::array<aptrack_detail::RgbStop, 7> kStops = {{
        {33, 102, 172},
        {67, 147, 195},
        {146, 197, 222},
        {247, 247, 247},
        {244, 165, 130},
        {214, 96, 77},
        {178, 24, 43}
    }};
    static const std::array<juce::Colour, 256> kLut = aptrack_detail::buildLinearColourLut(kStops);
    return kLut;
}

inline juce::Colour sampleAuxColorMap(int colorMapId, float normalizedLevel)
{
    const float safeLevel = std::isfinite(normalizedLevel) ? normalizedLevel : 0.0f;
    const float level = std::clamp(safeLevel, 0.0f, 1.0f);
    const size_t lutIndex = static_cast<size_t>(std::clamp(static_cast<int>(std::lround(level * 255.0f)), 0, 255));

    switch (colorMapId)
    {
    case 0: // Viridis
        return getViridisLut()[lutIndex];
    case 1: // Inferno
        return getInfernoLut()[lutIndex];
    case 2: // CoolWarm (Thermal)
        return getCoolWarmLut()[lutIndex];
    case 3: // Gray
        return juce::Colour::fromFloatRGBA(level, level, level, 1.0f);
    default:
        return getViridisLut()[lutIndex];
    }
}

inline double chooseNiceTickStepMs(double visibleSpanMs, int availableHeightPx)
{
    if (visibleSpanMs <= 0.0 || availableHeightPx <= 0)
    {
        return 50.0;
    }

    static constexpr std::array<double, 9> kSteps = {
        1.0, 2.0, 5.0, 10.0, 20.0, 50.0, 100.0, 200.0, 500.0
    };

    const double heightPx = static_cast<double>(availableHeightPx);
    for (double step : kSteps)
    {
        if ((step / visibleSpanMs) * heightPx >= 28.0)
        {
            return step;
        }
    }

    return 500.0;
}
