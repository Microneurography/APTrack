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

#include "MultiChannelGridPanel.h"
#include <algorithm>
#include <cmath>

MultiChannelGridPanel::MultiChannelGridPanel()
{
    peakModeButton = std::make_unique<TextButton>("Mean");
    peakModeButton->setColour(TextButton::buttonColourId, Colour(0xff2c313c));
    peakModeButton->setColour(TextButton::textColourOffId, Colour(0xffe8ecf2));
    peakModeButton->setTooltip("Toggle between mean peak across unit hits and latest sweep peak");
    peakModeButton->onClick = [this]()
    {
        showMeanPeak = !showMeanPeak;
        peakModeButton->setButtonText(showMeanPeak ? "Mean" : "Last");
        repaint();
    };
    addAndMakeVisible(peakModeButton.get());
}

void MultiChannelGridPanel::updateSnapshot(const MultiChannelUnitSnapshot &newSnapshot,
                                           int colorMapId,
                                           float lowThresh,
                                           float detThresh,
                                           float highThresh)
{
    snapshot = newSnapshot;
    cachedColorMapId = (colorMapId == kLines) ? kInferno : colorMapId;
    cachedLowThresh = lowThresh;
    cachedDetThresh = detThresh;
    cachedHighThresh = std::max(highThresh, lowThresh + 1.0f);
    rebuildHitBoxes();
    repaint();
}

float MultiChannelGridPanel::getDisplayPeak(const ChannelPeakSummary &ch) const
{
    return (showMeanPeak && ch.hitCount > 0) ? ch.meanPeakUv : ch.lastPeakUv;
}

Colour MultiChannelGridPanel::computeTileColour(float peakUv, float scaleMaxUv) const
{
    const float effectiveLow = std::min(cachedLowThresh, scaleMaxUv * 0.2f);
    const float effectiveHigh = std::max(scaleMaxUv, effectiveLow + 1.0f);
    const float norm = std::clamp((peakUv - effectiveLow) / (effectiveHigh - effectiveLow), 0.0f, 1.0f);
    return sampleColorMap(cachedColorMapId, norm, peakUv, cachedDetThresh, effectiveHigh);
}

Colour MultiChannelGridPanel::chooseContrastTextColour(Colour bg)
{
    const float luma = 0.299f * bg.getFloatRed() + 0.587f * bg.getFloatGreen() + 0.114f * bg.getFloatBlue();
    return (luma > 0.56f) ? Colour(0xff101318) : Colour(0xfff1f5fb);
}

void MultiChannelGridPanel::resized()
{
    auto area = getLocalBounds().reduced(6);

    auto header = area.removeFromTop(24);
    peakModeButton->setBounds(header.removeFromRight(48).reduced(0, 1));

    area.removeFromTop(4);
    footerArea = area.removeFromBottom(20);
    area.removeFromBottom(4);

    const int allHeight = std::max(90, static_cast<int>(area.getHeight() * 0.54f));
    allChannelsArea = area.removeFromTop(allHeight);
    area.removeFromTop(6);
    refinedArea = area;

    rebuildHitBoxes();
}

void MultiChannelGridPanel::rebuildHitBoxes()
{
    tileHitBoxes.clear();

    // All-channels shaft grid layout
    {
        auto gridArea = allChannelsArea;
        gridArea.removeFromTop(16); // section title
        const int n = static_cast<int>(snapshot.allChannels.size());
        if (n > 0 && gridArea.getWidth() > 10 && gridArea.getHeight() > 10)
        {
            int cols = 1;
            if (n <= 4)
                cols = std::min(n, 2);
            else if (n <= 16)
                cols = 2;
            else
                cols = 4;

            const int rows = (n + cols - 1) / cols;
            const float gap = 2.0f;
            const float cellW = (static_cast<float>(gridArea.getWidth()) - gap * static_cast<float>(cols - 1)) / static_cast<float>(cols);
            const float cellH = (static_cast<float>(gridArea.getHeight()) - gap * static_cast<float>(rows - 1)) / static_cast<float>(rows);

            for (int i = 0; i < n; ++i)
            {
                const int r = i / cols;
                const int c = i % cols;
                TileHitBox box;
                box.bounds = juce::Rectangle<float>(
                    static_cast<float>(gridArea.getX()) + static_cast<float>(c) * (cellW + gap),
                    static_cast<float>(gridArea.getY()) + static_cast<float>(r) * (cellH + gap),
                    std::max(1.0f, cellW),
                    std::max(1.0f, cellH));
                box.channelIndex = snapshot.allChannels[static_cast<size_t>(i)].globalChannelIndex;
                box.fromRefinedGrid = false;
                box.entryIndex = static_cast<size_t>(i);
                tileHitBoxes.push_back(box);
            }
        }
    }

    // Refined consistent-channels smaller grid layout
    {
        auto gridArea = refinedArea;
        gridArea.removeFromTop(18); // section title
        const int m = static_cast<int>(snapshot.consistentChannels.size());
        if (m > 0 && gridArea.getWidth() > 10 && gridArea.getHeight() > 10)
        {
            int cols = 1;
            if (m == 1)
                cols = 1;
            else if (m <= 6)
                cols = 2;
            else
                cols = 3;

            const int rows = (m + cols - 1) / cols;
            const float gap = 4.0f;
            const float cellW = (static_cast<float>(gridArea.getWidth()) - gap * static_cast<float>(cols - 1)) / static_cast<float>(cols);
            const float cellH = std::min(68.0f, (static_cast<float>(gridArea.getHeight()) - gap * static_cast<float>(rows - 1)) / static_cast<float>(rows));

            for (int i = 0; i < m; ++i)
            {
                const int r = i / cols;
                const int c = i % cols;
                TileHitBox box;
                box.bounds = juce::Rectangle<float>(
                    static_cast<float>(gridArea.getX()) + static_cast<float>(c) * (cellW + gap),
                    static_cast<float>(gridArea.getY()) + static_cast<float>(r) * (cellH + gap),
                    std::max(1.0f, cellW),
                    std::max(1.0f, cellH));
                box.channelIndex = snapshot.consistentChannels[static_cast<size_t>(i)].globalChannelIndex;
                box.fromRefinedGrid = true;
                box.entryIndex = static_cast<size_t>(i);
                tileHitBoxes.push_back(box);
            }
        }
    }
}

void MultiChannelGridPanel::paint(Graphics &g)
{
    g.fillAll(Colour(0xff1b1e25));
    g.setColour(Colour(0xff343a46));
    g.drawRect(getLocalBounds(), 1);

    auto area = getLocalBounds().reduced(6);
    auto header = area.removeFromTop(24);
    header.removeFromRight(52); // space for Mean/Last button

    const Colour unitColour = (snapshot.unitIndex >= 0) ? getSpikeGroupColour(snapshot.unitIndex) : Colour(0xff8fa3bf);
    if (snapshot.unitIndex >= 0)
    {
        g.setColour(unitColour);
        g.fillEllipse(static_cast<float>(header.getX()) + 1.0f, static_cast<float>(header.getCentreY()) - 4.0f, 8.0f, 8.0f);
        header.removeFromLeft(13);
    }

    g.setColour(Colour(0xffe8ecf2));
    g.setFont(Font(FontOptions(12.5f).withStyle("Bold")));
    const String title = (snapshot.unitIndex >= 0)
                             ? ("Unit #" + String(snapshot.unitIndex + 1) + " Channels")
                             : ("Channels (" + String(static_cast<int>(snapshot.allChannels.size())) + ")");
    g.drawText(title, header, Justification::centredLeft, true);

    // Determine dynamic peak scale so colors remain informative across signal ranges
    float maxObservedPeak = cachedHighThresh;
    float gridPeakMax = 0.0f;
    for (const auto &ch : snapshot.allChannels)
    {
        gridPeakMax = std::max(gridPeakMax, getDisplayPeak(ch));
    }
    if (gridPeakMax > 0.0f)
    {
        maxObservedPeak = std::max(cachedHighThresh, gridPeakMax);
    }

    // Section 1: All Channels (Shaft overview)
    {
        auto titleRow = allChannelsArea.withHeight(15);
        g.setColour(Colour(0xff9aa5b5));
        g.setFont(Font(FontOptions(10.5f).withStyle("Bold")));
        const String allHeader = "ALL CHANNELS (" + String(static_cast<int>(snapshot.allChannels.size())) + ")";
        g.drawText(allHeader, titleRow, Justification::centredLeft, true);

        if (snapshot.allChannels.empty())
        {
            auto emptyRect = allChannelsArea.withTrimmedTop(16);
            g.setColour(Colour(0xff232730));
            g.fillRoundedRectangle(emptyRect.toFloat(), 4.0f);
            g.setColour(Colour(0xff7f8a9a));
            g.setFont(Font(FontOptions(11.0f)));
            g.drawText("No channels active", emptyRect, Justification::centred, true);
        }
    }

    // Section 2: Refined Consistent Channels
    {
        auto titleRow = refinedArea.withHeight(16);
        g.setColour(Colour(0xff6ee7b7));
        g.setFont(Font(FontOptions(10.5f).withStyle("Bold")));
        String refinedHeader = "CONSISTENT PEAKS (" + String(static_cast<int>(snapshot.consistentChannels.size())) + ")";
        g.drawText(refinedHeader, titleRow, Justification::centredLeft, true);

        if (snapshot.consistentChannels.empty())
        {
            auto emptyRect = refinedArea.withTrimmedTop(18);
            g.setColour(Colour(0xff232730));
            g.fillRoundedRectangle(emptyRect.toFloat(), 4.0f);
            g.setColour(Colour(0xff8a96a8));
            g.setFont(Font(FontOptions(11.0f)));
            String msg;
            if (snapshot.unitIndex < 0)
            {
                msg = "Select a unit to isolate\nconsistent-timing channels";
            }
            else if (snapshot.hitCount < snapshot.minHitsForConsistency)
            {
                msg = "Waiting for hits (" + String(snapshot.hitCount) + "/" + String(snapshot.minHitsForConsistency) + ")\nto detect consistent peaks";
            }
            else
            {
                msg = "No secondary channels with\nconsistent peak timing yet";
            }
            g.drawFittedText(msg, emptyRect.reduced(6), Justification::centred, 3);
        }
    }

    // Draw all tiles
    for (const auto &box : tileHitBoxes)
    {
        const auto &vec = box.fromRefinedGrid ? snapshot.consistentChannels : snapshot.allChannels;
        if (box.entryIndex >= vec.size())
        {
            continue;
        }
        const auto &ch = vec[box.entryIndex];
        const float peakUv = getDisplayPeak(ch);
        const Colour bg = computeTileColour(peakUv, maxObservedPeak);
        const Colour fg = chooseContrastTextColour(bg);

        g.setColour(bg);
        g.fillRoundedRectangle(box.bounds, box.fromRefinedGrid ? 4.0f : 2.5f);

        const bool isHovered = (hoveredChannelIndex == ch.globalChannelIndex && hoveredFromRefined == box.fromRefinedGrid);
        if (ch.isPrimary)
        {
            g.setColour(unitColour);
            g.drawRoundedRectangle(box.bounds.reduced(0.75f), box.fromRefinedGrid ? 4.0f : 2.5f, 2.0f);
        }
        else if (ch.isViewed)
        {
            g.setColour(Colours::white.withAlpha(0.9f));
            g.drawRoundedRectangle(box.bounds.reduced(0.5f), box.fromRefinedGrid ? 4.0f : 2.5f, 1.4f);
        }
        else if (isHovered)
        {
            g.setColour(Colours::white.withAlpha(0.7f));
            g.drawRoundedRectangle(box.bounds.reduced(0.5f), box.fromRefinedGrid ? 4.0f : 2.5f, 1.2f);
        }
        else
        {
            g.setColour(Colour(0xff101318).withAlpha(0.45f));
            g.drawRoundedRectangle(box.bounds, box.fromRefinedGrid ? 4.0f : 2.5f, 0.8f);
        }

        if (!box.fromRefinedGrid)
        {
            // Compact all-channels tile
            if (ch.isConsistent && !ch.isPrimary)
            {
                g.setColour(Colour(0xff34d399));
                g.fillEllipse(box.bounds.getRight() - 6.5f, box.bounds.getY() + 2.5f, 4.5f, 4.5f);
            }

            g.setColour(fg);
            const String chLabel = ch.channelName.empty() ? ("C" + String(ch.localChannelIndex + 1)) : String(ch.channelName);
            const String peakStr = String(peakUv, peakUv >= 100.0f ? 0 : 1);

            if (box.bounds.getHeight() >= 22.0f)
            {
                auto topHalf = box.bounds.withHeight(box.bounds.getHeight() * 0.5f).reduced(2.0f, 0.0f);
                auto botHalf = box.bounds.withTrimmedTop(box.bounds.getHeight() * 0.5f).reduced(2.0f, 0.0f);
                g.setFont(Font(FontOptions(9.5f).withStyle("Bold")));
                g.drawText(chLabel, topHalf.toNearestInt(), Justification::centredLeft, true);
                g.setFont(Font(FontOptions(9.5f)));
                g.drawText(peakStr, botHalf.toNearestInt(), Justification::centredRight, true);
            }
            else
            {
                g.setFont(Font(FontOptions(9.0f)));
                g.drawText(chLabel + " " + peakStr, box.bounds.reduced(2.0f, 0.0f).toNearestInt(), Justification::centred, true);
            }
        }
        else
        {
            // Refined consistent-channel tile
            auto inner = box.bounds.reduced(4.0f, 3.0f);
            auto barRect = inner.removeFromBottom(3.5f);

            // Consistency progress bar along bottom edge
            g.setColour(Colour(0xff101318).withAlpha(0.55f));
            g.fillRoundedRectangle(barRect, 1.5f);
            g.setColour(Colour(0xff34d399));
            g.fillRoundedRectangle(barRect.withWidth(barRect.getWidth() * std::clamp(ch.consistencyScore, 0.0f, 1.0f)), 1.5f);

            inner.removeFromBottom(2.0f);

            auto topRow = inner.removeFromTop(14.0f);
            g.setColour(fg);
            g.setFont(Font(FontOptions(11.0f).withStyle("Bold")));
            const String chLabel = ch.channelName.empty() ? ("CH" + String(ch.localChannelIndex + 1)) : String(ch.channelName);
            g.drawText(chLabel, topRow.toNearestInt(), Justification::centredLeft, true);

            if (ch.isPrimary || ch.isMaxPeak)
            {
                const String badge = ch.isPrimary ? "PRI" : "MAX";
                const Colour badgeBg = ch.isPrimary ? unitColour : Colour(0xfffbbf24);
                auto badgeRect = topRow.removeFromRight(28.0f).reduced(0.0f, 1.0f);
                g.setColour(badgeBg);
                g.fillRoundedRectangle(badgeRect, 2.5f);
                g.setColour(Colour(0xff101318));
                g.setFont(Font(FontOptions(8.5f).withStyle("Bold")));
                g.drawText(badge, badgeRect.toNearestInt(), Justification::centred, false);
            }

            g.setColour(fg);
            g.setFont(Font(FontOptions(11.5f).withStyle("Bold")));
            auto midRow = inner.removeFromTop(15.0f);
            g.drawText(String(peakUv, 1) + " uV", midRow.toNearestInt(), Justification::centredLeft, true);

            if (inner.getHeight() >= 10.0f)
            {
                g.setColour(fg.withAlpha(0.9f));
                g.setFont(Font(FontOptions(9.5f)));
                const String sign = (ch.meanLagMs >= 0.0f) ? "+" : "";
                const String timingStr = sign + String(ch.meanLagMs, 2) + " ms (±" + String(ch.lagStdMs, 2) + ")";
                g.drawText(timingStr, inner.toNearestInt(), Justification::centredLeft, true);
            }
        }
    }

    // Footer readout / hint
    g.setColour(Colour(0xff232730));
    g.fillRoundedRectangle(footerArea.toFloat(), 3.0f);
    g.setColour(Colour(0xffc5cedb));
    g.setFont(Font(FontOptions(10.0f)));

    String footerText = "Click: view ch | Shift/R-Click: set primary";
    if (hoveredChannelIndex >= 0)
    {
        const auto &vec = hoveredFromRefined ? snapshot.consistentChannels : snapshot.allChannels;
        if (hoveredEntryIndex < vec.size())
        {
            const auto &ch = vec[hoveredEntryIndex];
            const String chLabel = ch.channelName.empty() ? ("CH" + String(ch.localChannelIndex + 1)) : String(ch.channelName);
            if (ch.hitCount > 0)
            {
                const String sign = (ch.meanLagMs >= 0.0f) ? "+" : "";
                footerText = chLabel + " | " + String(ch.meanPeakUv, 1) + " uV | " + sign + String(ch.meanLagMs, 2) + "±" + String(ch.lagStdMs, 2) + "ms | " + String(static_cast<int>(std::lround(ch.consistencyScore * 100.0f))) + "%";
            }
            else
            {
                footerText = chLabel + " | Peak " + String(ch.lastPeakUv, 1) + " uV";
            }
        }
    }
    g.drawText(footerText, footerArea.reduced(4, 0), Justification::centredLeft, true);
}

void MultiChannelGridPanel::mouseMove(const MouseEvent &e)
{
    const auto pos = e.position;
    int newHovered = -1;
    bool newRefined = false;
    size_t newIdx = 0;

    for (const auto &box : tileHitBoxes)
    {
        if (box.bounds.contains(pos))
        {
            newHovered = box.channelIndex;
            newRefined = box.fromRefinedGrid;
            newIdx = box.entryIndex;
            break;
        }
    }

    if (newHovered != hoveredChannelIndex || newRefined != hoveredFromRefined || newIdx != hoveredEntryIndex)
    {
        hoveredChannelIndex = newHovered;
        hoveredFromRefined = newRefined;
        hoveredEntryIndex = newIdx;
        repaint();
    }
}

void MultiChannelGridPanel::mouseExit(const MouseEvent &)
{
    if (hoveredChannelIndex != -1)
    {
        hoveredChannelIndex = -1;
        repaint();
    }
}

void MultiChannelGridPanel::mouseDown(const MouseEvent &e)
{
    const auto pos = e.position;
    for (const auto &box : tileHitBoxes)
    {
        if (box.bounds.contains(pos))
        {
            const bool assignPrimary = e.mods.isRightButtonDown() || e.mods.isShiftDown();
            if (assignPrimary)
            {
                if (onChannelAssignedAsPrimary)
                {
                    onChannelAssignedAsPrimary(box.channelIndex);
                }
            }
            else
            {
                if (onChannelSelectedForView)
                {
                    onChannelSelectedForView(box.channelIndex);
                }
            }
            return;
        }
    }
}
