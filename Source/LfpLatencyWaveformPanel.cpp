// LfpLatencyWaveformPanel.cpp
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

#include "LfpLatencyWaveformPanel.h"
#include <algorithm>
#include <array>
#include <cmath>

namespace
{
juce::String formatUvScale(float uv)
{
    if (uv >= 100.0f)
    {
        return juce::String(static_cast<int>(std::lround(uv)));
    }
    return juce::String(uv, 1);
}
} // namespace

LfpLatencyWaveformPanel::LfpLatencyWaveformPanel()
{
    resetAvgButton = std::make_unique<juce::TextButton>("Reset");
    resetAvgButton->setColour(juce::TextButton::buttonColourId, juce::Colour(0xff2f3540));
    resetAvgButton->setColour(juce::TextButton::textColourOffId, juce::Colour(0xffe8ecf2));
    resetAvgButton->setTooltip("Clear this unit's peak-aligned waveform ring buffer");
    resetAvgButton->setEnabled(false);
    resetAvgButton->onClick = [this]()
    {
        if (activeGroupIndex >= 0 && onResetUnitWaveforms)
        {
            onResetUnitWaveforms(activeGroupIndex);
        }
    };

    addAndMakeVisible(resetAvgButton.get());
}

void LfpLatencyWaveformPanel::resized()
{
    auto area = getLocalBounds().reduced(4, 4);
    auto header = area.removeFromTop(24);
    if (resetAvgButton != nullptr)
    {
        resetAvgButton->setBounds(header.removeFromRight(44).withSizeKeepingCentre(44, 18));
    }

    plotBounds = area.reduced(2, 2);
}

void LfpLatencyWaveformPanel::updateWaveform(const LfpLatencyProcessor &processor,
                                             int selectedGroupIndex,
                                             int centerSample,
                                             int halfWindow,
                                             float detectionThresholdUv,
                                             juce::Colour activeColour)
{
    activeGroupIndex = selectedGroupIndex;
    displayCenterSample = centerSample;
    displayHalfWindow = std::max(1, halfWindow);
    detectionThreshold = detectionThresholdUv;
    waveformColour = activeColour;

    if (activeGroupIndex >= 0)
    {
        hasData = processor.getUnitWaveformSnapshot(activeGroupIndex, snapshot);
        if (resetAvgButton != nullptr)
        {
            resetAvgButton->setEnabled(hasData && snapshot.avgSweepCount > 0);
        }
    }
    else
    {
        hasData = processor.getLiveRoiWaveformSnapshot(centerSample, halfWindow, snapshot);
        if (resetAvgButton != nullptr)
        {
            resetAvgButton->setEnabled(false);
        }
    }

    repaint();
}

void LfpLatencyWaveformPanel::paint(Graphics &g)
{
    const auto bounds = getLocalBounds().toFloat();
    g.setColour(juce::Colour(0xff202329));
    g.fillRoundedRectangle(bounds, 4.0f);
    g.setColour(juce::Colour(0xff4a4f59));
    g.drawRoundedRectangle(bounds.reduced(0.5f), 4.0f, 1.0f);

    auto header = getLocalBounds().reduced(4, 4).removeFromTop(24);
    header.removeFromRight(48); // Reserve space for resetAvgButton + gap

    // Right signed peak pill
    const int peakPillWidth = std::min(74, std::max(54, header.getWidth() / 3));
    const auto peakPillRect = header.removeFromRight(peakPillWidth).withSizeKeepingCentre(peakPillWidth, 18).toFloat();
    header.removeFromRight(4);

    const bool hasLatest = hasData && !snapshot.latestSamples.empty();
    const bool peakHit = hasLatest && std::isfinite(snapshot.latestSignedPeak)
                         && std::abs(snapshot.latestSignedPeak) >= detectionThreshold;
    const juce::String peakText = hasLatest && std::isfinite(snapshot.latestSignedPeak)
                                      ? ((snapshot.latestSignedPeak >= 0.0f ? "+" : "") + juce::String(snapshot.latestSignedPeak, 1) + " uV")
                                      : "-- uV";

    g.setColour(peakHit ? juce::Colour(0xff1b3b24) : juce::Colour(0xff282c34));
    g.fillRoundedRectangle(peakPillRect, 4.0f);
    g.setColour(peakHit ? juce::Colour(0xff4caf50) : juce::Colour(0xff454b54));
    g.drawRoundedRectangle(peakPillRect, 4.0f, 1.0f);
    g.setColour(peakHit ? juce::Colour(0xff81c784) : juce::Colour(0xffb8c0cc));
    g.setFont(juce::Font(juce::FontOptions(10.0f, juce::Font::bold)));
    g.drawText(peakText, peakPillRect, juce::Justification::centred, true);

    // Header title + badge left
    if (activeGroupIndex >= 0)
    {
        if (header.getWidth() >= 12)
        {
            const auto dotArea = header.removeFromLeft(7);
            const float dotX = static_cast<float>(dotArea.getX());
            const float dotY = static_cast<float>(dotArea.getCentreY()) - 3.5f;
            g.setColour(waveformColour);
            g.fillEllipse(dotX, dotY, 7.0f, 7.0f);
            header.removeFromLeft(5);
        }

        const int titleWidth = std::min(58, header.getWidth());
        const auto titleRect = header.removeFromLeft(titleWidth);
        g.setColour(juce::Colour(0xffe8ecf2));
        g.setFont(juce::Font(juce::FontOptions(12.0f, juce::Font::bold)));
        g.drawText("Unit " + juce::String(activeGroupIndex + 1), titleRect, juce::Justification::centredLeft, true);

        if (header.getWidth() >= 36)
        {
            header.removeFromLeft(4);
            const int avgCount = hasData ? std::max(0, snapshot.avgSweepCount) : 0;
            const juce::String badgeText = "Hits " + juce::String(avgCount);
            const int badgeWidth = std::min(52, header.getWidth());
            const auto badgeRect = header.removeFromLeft(badgeWidth).withSizeKeepingCentre(badgeWidth, 17).toFloat();
            g.setColour(juce::Colour(0xff2a2e36));
            g.fillRoundedRectangle(badgeRect, 3.5f);
            g.setColour(juce::Colour(0xff3d4350));
            g.drawRoundedRectangle(badgeRect, 3.5f, 1.0f);
            g.setColour(juce::Colour(0xff9ea7b5));
            g.setFont(juce::Font(juce::FontOptions(10.0f)));
            g.drawText(badgeText, badgeRect, juce::Justification::centred, true);
        }
    }
    else
    {
        const int titleWidth = std::min(64, header.getWidth());
        const auto titleRect = header.removeFromLeft(titleWidth);
        g.setColour(juce::Colour(0xffe8ecf2));
        g.setFont(juce::Font(juce::FontOptions(12.0f, juce::Font::bold)));
        g.drawText("ROI Live", titleRect, juce::Justification::centredLeft, true);

        if (header.getWidth() >= 34)
        {
            header.removeFromLeft(4);
            const int badgeWidth = std::min(40, header.getWidth());
            const auto badgeRect = header.removeFromLeft(badgeWidth).withSizeKeepingCentre(badgeWidth, 17).toFloat();
            g.setColour(juce::Colour(0xff2a2e36));
            g.fillRoundedRectangle(badgeRect, 3.5f);
            g.setColour(juce::Colour(0xff3d4350));
            g.drawRoundedRectangle(badgeRect, 3.5f, 1.0f);
            g.setColour(juce::Colour(0xff9ea7b5));
            g.setFont(juce::Font(juce::FontOptions(10.0f)));
            g.drawText("Live", badgeRect, juce::Justification::centred, true);
        }
    }

    if (plotBounds.isEmpty())
    {
        return;
    }

    const auto plotF = plotBounds.toFloat();
    g.setColour(juce::Colour(0xff14161a));
    g.fillRect(plotF);
    g.setColour(juce::Colour(0xff3a3f4a));
    g.drawRect(plotF, 1.0f);

    if (!hasData || snapshot.latestSamples.empty())
    {
        g.setColour(juce::Colour(0xff7a828e));
        g.setFont(juce::Font(juce::FontOptions(11.5f)));
        const juce::String emptyText = (activeGroupIndex >= 0)
                                           ? ("Unit " + juce::String(activeGroupIndex + 1) + ": waiting for hits...")
                                           : "Waiting for trigger...";
        g.drawText(emptyText, plotBounds, juce::Justification::centred, true);
        return;
    }

    float dataMaxAbs = 0.0f;
    for (float v : snapshot.latestSamples)
    {
        if (std::isfinite(v))
        {
            dataMaxAbs = std::max(dataMaxAbs, std::abs(v));
        }
    }
    for (float v : snapshot.averageSamples)
    {
        if (std::isfinite(v))
        {
            dataMaxAbs = std::max(dataMaxAbs, std::abs(v));
        }
    }
    if (snapshot.isUnitAligned)
    {
        for (const auto &trace : snapshot.recentTraces)
        {
            for (float v : trace)
            {
                if (std::isfinite(v))
                {
                    dataMaxAbs = std::max(dataMaxAbs, std::abs(v));
                }
            }
        }
    }

    const float maxAbsUv = std::max({10.0f, std::abs(detectionThreshold) * 1.25f, dataMaxAbs * 1.15f});
    const size_t nSamples = snapshot.latestSamples.size();
    const int maxIdx = static_cast<int>(nSamples) - 1;

    auto sampleToX = [&](int idx) -> float
    {
        if (nSamples <= 1)
        {
            return plotF.getCentreX();
        }
        const float norm = static_cast<float>(idx) / static_cast<float>(nSamples - 1);
        return plotF.getX() + norm * plotF.getWidth();
    };

    auto uvToY = [&](float uv) -> float
    {
        const float safeUv = std::isfinite(uv) ? uv : 0.0f;
        return plotF.getCentreY() - (safeUv / maxAbsUv) * (plotF.getHeight() * 0.46f);
    };

    {
        juce::Graphics::ScopedSaveState clipState(g);
        g.reduceClipRegion(plotBounds.reduced(1));

        // Dashed zero line and +/- detection threshold lines
        static constexpr std::array<float, 2> kDashPattern = {4.0f, 3.0f};
        const float zeroY = uvToY(0.0f);
        g.setColour(juce::Colours::white.withAlpha(0.22f));
        g.drawDashedLine(juce::Line<float>(plotF.getX(), zeroY, plotF.getRight(), zeroY),
                         kDashPattern.data(),
                         static_cast<int>(kDashPattern.size()),
                         1.0f);

        if (detectionThreshold > 0.0f)
        {
            const float posThreshY = uvToY(detectionThreshold);
            const float negThreshY = uvToY(-detectionThreshold);
            g.setColour(juce::Colour(0xff81c784).withAlpha(0.45f));
            g.drawDashedLine(juce::Line<float>(plotF.getX(), posThreshY, plotF.getRight(), posThreshY),
                             kDashPattern.data(),
                             static_cast<int>(kDashPattern.size()),
                             1.0f);
            g.drawDashedLine(juce::Line<float>(plotF.getX(), negThreshY, plotF.getRight(), negThreshY),
                             kDashPattern.data(),
                             static_cast<int>(kDashPattern.size()),
                             1.0f);
        }

        if (snapshot.isUnitAligned)
        {
            // Vertical dashed alignment line at centerOffset (0 ms peak center)
            const int alignIdx = std::clamp(snapshot.centerOffset, 0, maxIdx);
            const float alignX = sampleToX(alignIdx);
            g.setColour(juce::Colours::white.withAlpha(0.28f));
            g.drawDashedLine(juce::Line<float>(alignX, plotF.getY(), alignX, plotF.getBottom()),
                             kDashPattern.data(),
                             static_cast<int>(kDashPattern.size()),
                             1.0f);

            // Ghost traces
            for (const auto &trace : snapshot.recentTraces)
            {
                if (trace.size() < 2)
                {
                    continue;
                }
                juce::Path ghostPath;
                const size_t traceCount = trace.size();
                bool started = false;
                for (size_t i = 0; i < traceCount; ++i)
                {
                    const float v = trace[i];
                    if (!std::isfinite(v))
                    {
                        continue;
                    }
                    const float x = plotF.getX() + (static_cast<float>(i) / static_cast<float>(traceCount - 1)) * plotF.getWidth();
                    const float y = uvToY(v);
                    if (!started)
                    {
                        ghostPath.startNewSubPath(x, y);
                        started = true;
                    }
                    else
                    {
                        ghostPath.lineTo(x, y);
                    }
                }
                if (started)
                {
                    g.setColour(waveformColour.withAlpha(0.18f));
                    g.strokePath(ghostPath, juce::PathStrokeType(1.0f, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));
                }
            }

            // Latest hit trace
            if (nSamples >= 2)
            {
                juce::Path latestPath;
                bool started = false;
                for (size_t i = 0; i < nSamples; ++i)
                {
                    const float v = snapshot.latestSamples[i];
                    if (!std::isfinite(v))
                    {
                        continue;
                    }
                    const float x = sampleToX(static_cast<int>(i));
                    const float y = uvToY(v);
                    if (!started)
                    {
                        latestPath.startNewSubPath(x, y);
                        started = true;
                    }
                    else
                    {
                        latestPath.lineTo(x, y);
                    }
                }
                if (started)
                {
                    g.setColour(waveformColour.withAlpha(0.85f));
                    g.strokePath(latestPath, juce::PathStrokeType(1.3f, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));
                }
            }

            // Unit peak-aligned average trace cleanly on top
            if (snapshot.averageSamples.size() >= 2)
            {
                juce::Path avgPath;
                const size_t avgCount = snapshot.averageSamples.size();
                bool started = false;
                for (size_t i = 0; i < avgCount; ++i)
                {
                    const float v = snapshot.averageSamples[i];
                    if (!std::isfinite(v))
                    {
                        continue;
                    }
                    const float x = plotF.getX() + (static_cast<float>(i) / static_cast<float>(avgCount - 1)) * plotF.getWidth();
                    const float y = uvToY(v);
                    if (!started)
                    {
                        avgPath.startNewSubPath(x, y);
                        started = true;
                    }
                    else
                    {
                        avgPath.lineTo(x, y);
                    }
                }
                if (started)
                {
                    g.setColour(juce::Colour(0xffffd54f));
                    g.strokePath(avgPath, juce::PathStrokeType(2.0f, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));
                }
            }

            // Peak dot at latestPeakOffset (centerOffset)
            const int peakIdx = std::clamp((snapshot.latestPeakOffset >= 0) ? snapshot.latestPeakOffset : snapshot.centerOffset, 0, maxIdx);
            const float peakVal = snapshot.latestSamples[static_cast<size_t>(peakIdx)];
            if (std::isfinite(peakVal))
            {
                const float px = sampleToX(peakIdx);
                const float py = uvToY(peakVal);
                g.setColour(juce::Colour(0xff14161a));
                g.fillEllipse(px - 3.5f, py - 3.5f, 7.0f, 7.0f);
                g.setColour(waveformColour);
                g.fillEllipse(px - 2.5f, py - 2.5f, 5.0f, 5.0f);
            }
        }
        else
        {
            // Active ROI highlight band
            const int roiStart = std::clamp(snapshot.roiStartOffset, 0, maxIdx);
            const int roiEnd = std::clamp(snapshot.roiEndOffset, roiStart, maxIdx);
            const float roiX0 = sampleToX(roiStart);
            const float roiX1 = sampleToX(roiEnd);
            const float roiW = std::max(2.0f, roiX1 - roiX0);

            g.setColour(waveformColour.withAlpha(0.14f));
            g.fillRect(roiX0, plotF.getY(), roiW, plotF.getHeight());
            g.setColour(waveformColour.withAlpha(0.40f));
            g.drawLine(roiX0, plotF.getY(), roiX0, plotF.getBottom(), 1.0f);
            g.drawLine(roiX0 + roiW, plotF.getY(), roiX0 + roiW, plotF.getBottom(), 1.0f);

            // Live single-sweep waveform trace
            if (nSamples >= 2)
            {
                juce::Path latestPath;
                bool started = false;
                for (size_t i = 0; i < nSamples; ++i)
                {
                    const float v = snapshot.latestSamples[i];
                    if (!std::isfinite(v))
                    {
                        continue;
                    }
                    const float x = sampleToX(static_cast<int>(i));
                    const float y = uvToY(v);
                    if (!started)
                    {
                        latestPath.startNewSubPath(x, y);
                        started = true;
                    }
                    else
                    {
                        latestPath.lineTo(x, y);
                    }
                }
                if (started)
                {
                    g.setColour(waveformColour);
                    g.strokePath(latestPath, juce::PathStrokeType(1.7f, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));
                }
            }

            // Small filled dot at latestPeakOffset
            if (snapshot.latestPeakOffset >= 0)
            {
                const int peakIdx = std::clamp(snapshot.latestPeakOffset, 0, maxIdx);
                const float peakVal = snapshot.latestSamples[static_cast<size_t>(peakIdx)];
                if (std::isfinite(peakVal))
                {
                    const float px = sampleToX(peakIdx);
                    const float py = uvToY(peakVal);
                    g.setColour(juce::Colour(0xff14161a));
                    g.fillEllipse(px - 3.5f, py - 3.5f, 7.0f, 7.0f);
                    g.setColour(waveformColour);
                    g.fillEllipse(px - 2.5f, py - 2.5f, 5.0f, 5.0f);
                }
            }
        }
    }

    // Corner Y scale labels
    g.setFont(juce::Font(juce::FontOptions(9.5f)));
    g.setColour(juce::Colour(0xff9ea7b5));
    const juce::String yScaleText = formatUvScale(maxAbsUv);
    g.drawText("+" + yScaleText + " uV",
               plotBounds.getX() + 4,
               plotBounds.getY() + 2,
               70,
               12,
               juce::Justification::topLeft,
               false);
    g.drawText("-" + yScaleText + " uV",
               plotBounds.getX() + 4,
               plotBounds.getBottom() - 25,
               70,
               12,
               juce::Justification::bottomLeft,
               false);

    // Bottom time axis labels
    const double sr = (std::isfinite(snapshot.sampleRate) && snapshot.sampleRate > 0.0) ? snapshot.sampleRate : 30000.0;
    g.setColour(juce::Colour(0xff8e96a4));
    const auto timeRow = plotBounds.withTop(std::max(plotBounds.getY(), plotBounds.getBottom() - 13)).reduced(4, 0);

    if (snapshot.isUnitAligned)
    {
        const int alignOffset = std::clamp(snapshot.centerOffset, 0, std::max(0, maxIdx));
        const double preMs = (static_cast<double>(alignOffset) * 1000.0) / sr;
        const double postMs = (static_cast<double>(std::max(0, static_cast<int>(nSamples) - 1 - alignOffset)) * 1000.0) / sr;
        g.drawText("-" + juce::String(preMs, 1) + " ms", timeRow, juce::Justification::bottomLeft, false);
        g.drawText("0.0 ms", timeRow, juce::Justification::centredBottom, false);
        g.drawText("+" + juce::String(postMs, 1) + " ms", timeRow, juce::Justification::bottomRight, false);
    }
    else
    {
        const double halfSpanMs = (nSamples > 1)
                                      ? ((static_cast<double>(nSamples - 1) * 0.5 * 1000.0) / sr)
                                      : ((static_cast<double>(displayHalfWindow) * 1000.0) / sr);
        const double centerMs = (static_cast<double>(displayCenterSample) * 1000.0) / sr;
        g.drawText("-" + juce::String(halfSpanMs, 1) + " ms", timeRow, juce::Justification::bottomLeft, false);
        g.drawText(juce::String(centerMs, 1) + " ms", timeRow, juce::Justification::centredBottom, false);
        g.drawText("+" + juce::String(halfSpanMs, 1) + " ms", timeRow, juce::Justification::bottomRight, false);
    }
}
