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

#include "APSearchVisualizer.h"
#include <algorithm>
#include <cmath>

namespace
{
void styleDarkButton(juce::TextButton &btn, bool active = false, juce::Colour activeBg = juce::Colour(0xff264f6b))
{
    btn.setColour(juce::TextButton::buttonColourId, active ? activeBg : juce::Colour(0xff262b34));
    btn.setColour(juce::TextButton::buttonOnColourId, activeBg);
    btn.setColour(juce::TextButton::textColourOffId, active ? juce::Colour(0xffe0f7fa) : juce::Colour(0xffcbd5e1));
    btn.setColour(juce::TextButton::textColourOnId, juce::Colour(0xffe0f7fa));
}

void styleDarkCombo(juce::ComboBox &box)
{
    box.setJustificationType(juce::Justification::centredLeft);
    box.setColour(juce::ComboBox::backgroundColourId, juce::Colour(0xff1b1f26));
    box.setColour(juce::ComboBox::textColourId, juce::Colour(0xffe2e8f0));
    box.setColour(juce::ComboBox::outlineColourId, juce::Colour(0xff3c434f));
    box.setColour(juce::ComboBox::arrowColourId, juce::Colour(0xffcbd5e1));
}

juce::String formatTimeOffset(int secondsAgo)
{
    if (secondsAgo <= 0)
    {
        return "Now";
    }
    const int mins = secondsAgo / 60;
    const int secs = secondsAgo % 60;
    if (mins > 0)
    {
        return "-" + juce::String(mins) + ":" + juce::String(secs).paddedLeft('0', 2);
    }
    return "-" + juce::String(secs) + "s";
}
} // namespace

APSearchVisualizer::APSearchVisualizer(APSearchProcessor *processorPtr)
    : Visualizer(processorPtr), processor(processorPtr)
{
    refreshRate = 20;

    span30sButton = std::make_unique<juce::TextButton>("30 s");
    span30sButton->onClick = [this]() {
        if (processor != nullptr)
        {
            processor->setTimeSpanSec(30);
            updateSpanButtonStyles();
            repaint();
        }
    };
    addAndMakeVisible(*span30sButton);

    span2mButton = std::make_unique<juce::TextButton>("2 min");
    span2mButton->onClick = [this]() {
        if (processor != nullptr)
        {
            processor->setTimeSpanSec(120);
            updateSpanButtonStyles();
            repaint();
        }
    };
    addAndMakeVisible(*span2mButton);

    span5mButton = std::make_unique<juce::TextButton>("5 min");
    span5mButton->onClick = [this]() {
        if (processor != nullptr)
        {
            processor->setTimeSpanSec(300);
            updateSpanButtonStyles();
            repaint();
        }
    };
    addAndMakeVisible(*span5mButton);

    channelCombo = std::make_unique<juce::ComboBox>("SearchChannelCombo");
    styleDarkCombo(*channelCombo);
    channelCombo->onChange = [this]() {
        const int id = channelCombo->getSelectedId();
        if (id > 0 && processor != nullptr)
        {
            processor->setDataChannelIndex(id - 1);
        }
    };
    addAndMakeVisible(*channelCombo);

    bandpassButton = std::make_unique<juce::TextButton>("500-3k Hz");
    bandpassButton->setTooltip("Apply 500 Hz - 3000 Hz display/search bandpass filter");
    bandpassButton->onClick = [this]() {
        if (processor != nullptr)
        {
            processor->setBandpassEnabled(!processor->isBandpassEnabled());
            updateFilterButtonStyles();
        }
    };
    addAndMakeVisible(*bandpassButton);

    notchButton = std::make_unique<juce::TextButton>("50 Hz Notch");
    notchButton->setTooltip("Apply 50 Hz + 150 Hz mains notch filter for touch-noise rejection");
    notchButton->onClick = [this]() {
        if (processor != nullptr)
        {
            processor->setNotch50HzEnabled(!processor->isNotch50HzEnabled());
            updateFilterButtonStyles();
        }
    };
    addAndMakeVisible(*notchButton);

    autoScaleButton = std::make_unique<juce::TextButton>("Auto Scale");
    styleDarkButton(*autoScaleButton, false);
    autoScaleButton->onClick = [this]() {
        if (processor != nullptr)
        {
            processor->autoScaleDisplay();
        }
    };
    addAndMakeVisible(*autoScaleButton);

    clearButton = std::make_unique<juce::TextButton>("Clear");
    styleDarkButton(*clearButton, false);
    clearButton->onClick = [this]() {
        if (processor != nullptr)
        {
            processor->clearHistory();
        }
    };
    addAndMakeVisible(*clearButton);

    logButton = std::make_unique<juce::TextButton>("Log SNR to MessageCenter");
    styleDarkButton(*logButton, true, juce::Colour(0xff255d2b));
    logButton->onClick = [this]() {
        if (processor != nullptr)
        {
            processor->logCurrentStatusToMessageCenter();
        }
    };
    addAndMakeVisible(*logButton);

    syncToolbarFromProcessor(true);
    startCallbacks();
}

APSearchVisualizer::~APSearchVisualizer()
{
    stopCallbacks();
    processor = nullptr;
}

void APSearchVisualizer::updateSpanButtonStyles()
{
    const int span = processor ? processor->getTimeSpanSec() : 120;
    if (span30sButton) styleDarkButton(*span30sButton, span <= 45);
    if (span2mButton) styleDarkButton(*span2mButton, span > 45 && span <= 180);
    if (span5mButton) styleDarkButton(*span5mButton, span > 180);
}

void APSearchVisualizer::updateFilterButtonStyles()
{
    const bool bp = processor ? processor->isBandpassEnabled() : true;
    const bool notch = processor ? processor->isNotch50HzEnabled() : true;
    if (bandpassButton) styleDarkButton(*bandpassButton, bp, juce::Colour(0xff264f6b));
    if (notchButton) styleDarkButton(*notchButton, notch, juce::Colour(0xff264f6b));
}

void APSearchVisualizer::syncToolbarFromProcessor(bool forceRebuildChannels)
{
    if (processor == nullptr)
    {
        return;
    }

    const int numChannels = processor->getTotalContinuousChannels();
    if (channelCombo && (forceRebuildChannels || numChannels != lastChannelCount))
    {
        channelCombo->clear(juce::dontSendNotification);
        for (int i = 0; i < numChannels; ++i)
        {
            const ContinuousChannel *ch = processor->getContinuousChannel(i);
            const juce::String name = (ch != nullptr) ? ch->getName() : ("Ch " + juce::String(i + 1));
            channelCombo->addItem(name, i + 1);
        }
        lastChannelCount = numChannels;
    }

    if (channelCombo)
    {
        if (numChannels > 0)
        {
            const int sel = std::clamp(processor->getDataChannelIndex(), 0, numChannels - 1);
            channelCombo->setSelectedId(sel + 1, juce::dontSendNotification);
        }
        else
        {
            channelCombo->setSelectedId(0, juce::dontSendNotification);
        }
    }

    updateSpanButtonStyles();
    updateFilterButtonStyles();
    lastSeenRevision = processor->getStateRevision();
}

void APSearchVisualizer::resized()
{
    const int pad = 12;
    auto area = getLocalBounds().reduced(pad);

    toolbarBounds = area.removeFromTop(40);
    area.removeFromTop(8);
    mainCardBounds = area;

    // Layout toolbar controls
    int x = toolbarBounds.getX() + 132;
    const int ty = toolbarBounds.getY() + 7;
    const int th = 26;

    if (span30sButton) { span30sButton->setBounds(x, ty, 48, th); x += 50; }
    if (span2mButton)  { span2mButton->setBounds(x, ty, 54, th);  x += 56; }
    if (span5mButton)  { span5mButton->setBounds(x, ty, 54, th);  x += 66; }

    if (channelCombo)  { channelCombo->setBounds(x, ty, 130, th); x += 140; }
    if (bandpassButton){ bandpassButton->setBounds(x, ty, 84, th); x += 90; }
    if (notchButton)   { notchButton->setBounds(x, ty, 88, th); }

    int rx = toolbarBounds.getRight() - 8;
    if (clearButton)     { rx -= 66; clearButton->setBounds(rx, ty, 66, th); rx -= 8; }
    if (autoScaleButton) { rx -= 86; autoScaleButton->setBounds(rx, ty, 86, th); }

    // Layout main card: header (28px), plot area, bottom strip (44px)
    auto cardInner = mainCardBounds.reduced(12, 10);
    cardInner.removeFromTop(24); // header row
    bottomStripBounds = cardInner.removeFromBottom(40);
    cardInner.removeFromBottom(18); // x-axis tick labels

    const int yAxisMargin = 54;
    const int gapBetweenPlots = 22;
    const int totalPlotW = std::max(200, cardInner.getWidth() - yAxisMargin - gapBetweenPlots);
    const int distW = std::clamp(static_cast<int>(totalPlotW * 0.24f), 150, 290);
    const int traceW = std::max(120, totalPlotW - distW);

    const int plotLeft = cardInner.getX() + yAxisMargin;
    const int rasterH = 18;

    rasterBounds = juce::Rectangle<int>(plotLeft, cardInner.getY(), traceW, rasterH);
    tracePlotBounds = juce::Rectangle<int>(plotLeft, cardInner.getY() + rasterH + 2,
                                           traceW, std::max(80, cardInner.getHeight() - rasterH - 2));
    distPlotBounds = juce::Rectangle<int>(tracePlotBounds.getRight() + gapBetweenPlots,
                                          tracePlotBounds.getY(),
                                          distW,
                                          tracePlotBounds.getHeight());

    if (logButton)
    {
        const int btnW = std::min(210, distW);
        logButton->setBounds(distPlotBounds.getRight() - btnW,
                             bottomStripBounds.getY() + 6,
                             btnW,
                             28);
    }
}

void APSearchVisualizer::refreshState()
{
    syncToolbarFromProcessor(false);
    repaint();
}

void APSearchVisualizer::updateSettings()
{
    syncToolbarFromProcessor(true);
    repaint();
}

void APSearchVisualizer::refresh()
{
    if (processor != nullptr)
    {
        if (processor->getStateRevision() != lastSeenRevision)
        {
            syncToolbarFromProcessor(false);
        }
        snapshot = processor->getDisplaySnapshot();
    }
    repaint();
}

void APSearchVisualizer::beginAnimation()
{
    startCallbacks();
}

void APSearchVisualizer::endAnimation()
{
    // Keep lightweight repaint active if user adjusts threshold while paused
}

void APSearchVisualizer::timerCallback()
{
    refresh();
}

float APSearchVisualizer::uvToY(float uv) const
{
    const float range = std::max(15.0f, snapshot.displayRangeUv);
    const float top = static_cast<float>(tracePlotBounds.getY());
    const float h = static_cast<float>(tracePlotBounds.getHeight());
    const float norm = (range - uv) / (2.0f * range); // +range -> top, -range -> bottom
    return top + std::clamp(norm, 0.0f, 1.0f) * h;
}

float APSearchVisualizer::yToUv(float y) const
{
    const float range = std::max(15.0f, snapshot.displayRangeUv);
    const float top = static_cast<float>(tracePlotBounds.getY());
    const float h = std::max(1.0f, static_cast<float>(tracePlotBounds.getHeight()));
    const float norm = (y - top) / h;
    return range * (1.0f - 2.0f * norm);
}

bool APSearchVisualizer::isNearThresholdHandle(juce::Point<float> pos) const
{
    const float detY = uvToY(snapshot.detectionThresholdUv);
    const bool inX = pos.x >= static_cast<float>(tracePlotBounds.getX())
                     && pos.x <= static_cast<float>(distPlotBounds.getRight());
    return inX && std::abs(pos.y - detY) <= 10.0f;
}

void APSearchVisualizer::mouseMove(const juce::MouseEvent &e)
{
    const bool nearLine = isNearThresholdHandle(e.position);
    if (nearLine != hoveringThreshold)
    {
        hoveringThreshold = nearLine;
        setMouseCursor(hoveringThreshold ? juce::MouseCursor::UpDownResizeCursor
                                         : juce::MouseCursor::NormalCursor);
        repaint();
    }
}

void APSearchVisualizer::mouseDown(const juce::MouseEvent &e)
{
    if (isNearThresholdHandle(e.position) && processor != nullptr)
    {
        draggingThreshold = true;
        setMouseCursor(juce::MouseCursor::UpDownResizeCursor);
    }
}

void APSearchVisualizer::mouseDrag(const juce::MouseEvent &e)
{
    if (draggingThreshold && processor != nullptr)
    {
        const float uv = std::clamp(yToUv(e.position.y), 2.0f, snapshot.displayRangeUv * 0.95f);
        processor->setDetectionThresholdUv(uv);
        snapshot.detectionThresholdUv = uv;
        repaint();
    }
}

void APSearchVisualizer::mouseUp(const juce::MouseEvent &)
{
    if (draggingThreshold)
    {
        draggingThreshold = false;
        setMouseCursor(hoveringThreshold ? juce::MouseCursor::UpDownResizeCursor
                                         : juce::MouseCursor::NormalCursor);
    }
}

void APSearchVisualizer::mouseWheelMove(const juce::MouseEvent &e, const juce::MouseWheelDetails &wheel)
{
    if (processor == nullptr || std::abs(wheel.deltaY) < 1e-4f)
    {
        return;
    }

    const bool overPlots = tracePlotBounds.contains(e.getPosition()) || distPlotBounds.contains(e.getPosition());
    if (!overPlots)
    {
        return;
    }

    const float curRange = processor->getDisplayRangeUv();
    const float factor = (wheel.deltaY > 0.0f) ? 0.88f : 1.14f;
    processor->setDisplayRangeUv(std::clamp(curRange * factor, 15.0f, 500.0f));
    repaint();
}

void APSearchVisualizer::paint(juce::Graphics &g)
{
    // Background matching APTrack dark theme
    g.fillAll(juce::Colour(0xff191c22));

    // Top toolbar card
    g.setColour(juce::Colour(0xff242830));
    g.fillRoundedRectangle(toolbarBounds.toFloat(), 6.0f);
    g.setColour(juce::Colour(0xff363c48));
    g.drawRoundedRectangle(toolbarBounds.toFloat(), 6.0f, 1.0f);

    g.setColour(juce::Colour(0xffe2e8f0));
    g.setFont(juce::Font(juce::FontOptions(14.0f, juce::Font::bold)));
    g.drawText("APTrack Search", toolbarBounds.getX() + 12, toolbarBounds.getY(), 116, toolbarBounds.getHeight(),
               juce::Justification::centredLeft, false);

    // Main unified card
    g.setColour(juce::Colour(0xff15181e));
    g.fillRoundedRectangle(mainCardBounds.toFloat(), 6.0f);
    g.setColour(juce::Colour(0xff343a46));
    g.drawRoundedRectangle(mainCardBounds.toFloat(), 6.0f, 1.0f);

    // Card titles & inline legend
    const int hdrY = mainCardBounds.getY() + 8;
    g.setColour(juce::Colour(0xffe2e8f0));
    g.setFont(juce::Font(juce::FontOptions(12.5f, juce::Font::bold)));
    const juce::String spanLabel = (snapshot.timeSpanSec >= 60)
                                       ? (juce::String(snapshot.timeSpanSec / 60) + "-Minute Rolling Envelope")
                                       : (juce::String(snapshot.timeSpanSec) + "s Rolling Envelope");
    g.drawText("Main Channel (" + spanLabel + ")", mainCardBounds.getX() + 14, hdrY, 320, 18,
               juce::Justification::centredLeft, false);

    // Legend pills
    const int legX = mainCardBounds.getX() + 336;
    if (legX + 280 < distPlotBounds.getX())
    {
        g.setFont(juce::Font(juce::FontOptions(10.5f)));
        g.setColour(juce::Colour(0xff525f73));
        g.fillRoundedRectangle(static_cast<float>(legX), static_cast<float>(hdrY + 4), 11.0f, 9.0f, 2.0f);
        g.setColour(juce::Colour(0xff94a3b8));
        g.drawText("Noise Envelope", legX + 15, hdrY, 88, 18, juce::Justification::centredLeft, false);

        g.setColour(juce::Colour(0xffff5252));
        g.drawLine(static_cast<float>(legX + 108), static_cast<float>(hdrY + 3),
                   static_cast<float>(legX + 108), static_cast<float>(hdrY + 14), 2.2f);
        g.setColour(juce::Colour(0xffffcdd2));
        g.drawText("Identified Spikes", legX + 115, hdrY, 96, 18, juce::Justification::centredLeft, false);

        g.setColour(juce::Colour(0x40ffb74d));
        g.fillRoundedRectangle(static_cast<float>(legX + 216), static_cast<float>(hdrY + 4), 10.0f, 9.0f, 2.0f);
        g.setColour(juce::Colour(0xff94a3b8));
        g.drawText("Touch/Noise Swell", legX + 230, hdrY, 110, 18, juce::Justification::centredLeft, false);
    }

    g.setColour(juce::Colour(0xffe2e8f0));
    g.setFont(juce::Font(juce::FontOptions(12.5f, juce::Font::bold)));
    g.drawText("Amplitude Distribution", distPlotBounds.getX(), hdrY, distPlotBounds.getWidth(), 18,
               juce::Justification::centredLeft, false);

    // ================= RASTER RAIL =================
    g.setColour(juce::Colour(0xff12161e));
    g.fillRect(rasterBounds);
    g.setColour(juce::Colour(0xff282e38));
    g.drawRect(rasterBounds, 1);

    g.setColour(juce::Colour(0xffff8a80));
    g.setFont(juce::Font(juce::FontOptions(9.5f, juce::Font::bold)));
    g.drawText("Spikes", rasterBounds.getX() - 48, rasterBounds.getY(), 42, rasterBounds.getHeight(),
               juce::Justification::centredRight, false);

    // ================= MAIN ENVELOPE PLOT =================
    g.setColour(juce::Colour(0xff0e1116));
    g.fillRect(tracePlotBounds);
    g.setColour(juce::Colour(0xff282e38));
    g.drawRect(tracePlotBounds, 1);

    // Y-axis gridlines & labels
    const float range = std::max(15.0f, snapshot.displayRangeUv);
    const float stepUv = (range <= 40.0f) ? 10.0f : ((range <= 90.0f) ? 20.0f : ((range <= 200.0f) ? 50.0f : 100.0f));
    g.setFont(juce::Font(juce::FontOptions(10.0f)));
    for (float uv = -std::floor(range / stepUv) * stepUv; uv <= range; uv += stepUv)
    {
        const float yy = uvToY(uv);
        if (std::abs(uv) < 0.01f)
        {
            g.setColour(juce::Colour(0xff334155));
            const float dashLengths[2] = {3.0f, 4.0f};
            g.drawDashedLine(juce::Line<float>(static_cast<float>(tracePlotBounds.getX()), yy,
                                               static_cast<float>(tracePlotBounds.getRight()), yy),
                             dashLengths, 2, 0.9f);
        }
        else
        {
            g.setColour(juce::Colour(0xff1c212b));
            g.drawHorizontalLine(static_cast<int>(std::lround(yy)),
                                 static_cast<float>(tracePlotBounds.getX() + 1),
                                 static_cast<float>(tracePlotBounds.getRight() - 1));
        }

        g.setColour(juce::Colour(0xff94a3b8));
        const juce::String lbl = (uv > 0.01f ? "+" : "") + juce::String(static_cast<int>(std::lround(uv))) + " uV";
        g.drawText(lbl, tracePlotBounds.getX() - 52, static_cast<int>(yy) - 7, 46, 14,
                   juce::Justification::centredRight, false);
    }

    // X-axis gridlines & time labels
    const int numTimeTicks = 6;
    const int spanSec = std::max(10, snapshot.timeSpanSec);
    for (int t = 0; t <= numTimeTicks; ++t)
    {
        const float frac = static_cast<float>(t) / static_cast<float>(numTimeTicks);
        const float tx = static_cast<float>(tracePlotBounds.getX()) + frac * static_cast<float>(tracePlotBounds.getWidth());
        if (t > 0 && t < numTimeTicks)
        {
            g.setColour(juce::Colour(0xff1c212b));
            g.drawVerticalLine(static_cast<int>(std::lround(tx)),
                               static_cast<float>(tracePlotBounds.getY() + 1),
                               static_cast<float>(tracePlotBounds.getBottom() - 1));
        }
        const int secsAgo = static_cast<int>(std::lround((1.0f - frac) * static_cast<float>(spanSec)));
        g.setColour(t == numTimeTicks ? juce::Colour(0xffe2e8f0) : juce::Colour(0xff64748b));
        g.setFont(juce::Font(juce::FontOptions(10.0f, t == numTimeTicks ? juce::Font::bold : juce::Font::plain)));
        const juce::Justification just = (t == 0) ? juce::Justification::centredLeft
                                                  : ((t == numTimeTicks) ? juce::Justification::centredRight
                                                                         : juce::Justification::centred);
        g.drawText(formatTimeOffset(secsAgo), static_cast<int>(tx) - 24, tracePlotBounds.getBottom() + 3, 48, 14, just, false);
    }

    // Render Envelope, Touch-Noise Swells, and Red Spike Lines
    const int desiredCols = std::max(1, spanSec * snapshot.columnsPerSecond);
    const int availCols = static_cast<int>(snapshot.columns.size());
    if (availCols > 0)
    {
        const int plotW = std::max(1, tracePlotBounds.getWidth());
        const float plotX = static_cast<float>(tracePlotBounds.getX());

        // Downsample / aggregate columns per horizontal pixel for fast, crisp rendering over 5 min
        juce::Path envUpperPath;
        juce::Path envLowerPath;
        bool startedEnv = false;

        struct PixelSpike
        {
            float x = 0.0f;
            float posUv = 0.0f;
            float negUv = 0.0f;
        };
        std::vector<PixelSpike> pixelSpikes;
        pixelSpikes.reserve(static_cast<size_t>(plotW));

        for (int px = 0; px < plotW; ++px)
        {
            // Map pixel [0..plotW-1] to column index in [0..desiredCols-1], right-aligned to Now
            const float f0 = static_cast<float>(px) / static_cast<float>(plotW);
            const float f1 = static_cast<float>(px + 1) / static_cast<float>(plotW);
            const int c0 = static_cast<int>(std::floor(f0 * static_cast<float>(desiredCols)));
            const int c1 = std::max(c0 + 1, static_cast<int>(std::ceil(f1 * static_cast<float>(desiredCols))));

            const int offset = desiredCols - availCols; // leading empty columns before data fills
            const int s0 = std::max(0, c0 - offset);
            const int s1 = std::min(availCols, c1 - offset);
            if (s0 >= s1)
            {
                continue;
            }

            float minUv = snapshot.columns[static_cast<size_t>(s0)].minUv;
            float maxUv = snapshot.columns[static_cast<size_t>(s0)].maxUv;
            bool anySpike = false;
            float bestSpikePos = 0.0f;
            float bestSpikeNeg = 0.0f;
            bool anyArtifact = false;

            for (int c = s0; c < s1; ++c)
            {
                const auto &col = snapshot.columns[static_cast<size_t>(c)];
                if (col.minUv < minUv) minUv = col.minUv;
                if (col.maxUv > maxUv) maxUv = col.maxUv;
                if (col.artifactFlag) anyArtifact = true;
                if (col.hasSpike)
                {
                    anySpike = true;
                    if (col.spikePosUv > bestSpikePos) bestSpikePos = col.spikePosUv;
                    if (col.spikeNegUv > bestSpikeNeg) bestSpikeNeg = col.spikeNegUv;
                }
            }

            const float xPos = plotX + static_cast<float>(px) + 0.5f;

            // Subtle amber tint for touch/mains noise swell
            if (anyArtifact)
            {
                g.setColour(juce::Colour(0x18ffb74d));
                g.drawVerticalLine(static_cast<int>(xPos),
                                   static_cast<float>(tracePlotBounds.getY() + 1),
                                   static_cast<float>(tracePlotBounds.getBottom() - 1));
            }

            const float yHi = uvToY(maxUv);
            const float yLo = uvToY(minUv);

            // Draw dense noise envelope column
            g.setColour(juce::Colour(0x90525f73));
            g.drawVerticalLine(static_cast<int>(xPos), yHi, yLo);

            if (!startedEnv)
            {
                envUpperPath.startNewSubPath(xPos, yHi);
                envLowerPath.startNewSubPath(xPos, yLo);
                startedEnv = true;
            }
            else
            {
                envUpperPath.lineTo(xPos, yHi);
                envLowerPath.lineTo(xPos, yLo);
            }

            if (anySpike)
            {
                pixelSpikes.push_back({xPos, bestSpikePos, bestSpikeNeg});
            }
        }

        if (startedEnv)
        {
            g.setColour(juce::Colour(0xd07c8ba1));
            g.strokePath(envUpperPath, juce::PathStrokeType(1.0f));
            g.strokePath(envLowerPath, juce::PathStrokeType(1.0f));
        }

        // Draw crisp RED lines for identified spikes + top raster ticks
        for (const auto &sp : pixelSpikes)
        {
            const float y1 = uvToY(sp.posUv);
            const float y2 = uvToY(-sp.negUv);
            g.setColour(juce::Colour(0xffff5252));
            g.drawLine(sp.x, y1, sp.x, y2, 1.8f);

            g.setColour(juce::Colour(0xffff8a80));
            g.fillEllipse(sp.x - 1.8f, y1 - 1.8f, 3.6f, 3.6f);

            g.setColour(juce::Colour(0xffff5252));
            g.drawLine(sp.x,
                       static_cast<float>(rasterBounds.getY() + 2),
                       sp.x,
                       static_cast<float>(rasterBounds.getBottom() - 2),
                       1.5f);
        }
    }
    else
    {
        g.setColour(juce::Colour(0xff64748b));
        g.setFont(juce::Font(juce::FontOptions(12.0f)));
        g.drawText("Waiting for signal on selected channel...", tracePlotBounds, juce::Justification::centred, false);
    }

    // ================= RIGHT PLOT: Y-AXIS-ALIGNED AMPLITUDE DISTRIBUTION =================
    g.setColour(juce::Colour(0xff0e1116));
    g.fillRect(distPlotBounds);
    g.setColour(juce::Colour(0xff282e38));
    g.drawRect(distPlotBounds, 1);

    // Zero line inside distribution
    const float yZero = uvToY(0.0f);
    g.setColour(juce::Colour(0xff334155));
    const float zeroDash[2] = {2.0f, 4.0f};
    g.drawDashedLine(juce::Line<float>(static_cast<float>(distPlotBounds.getX() + 1), yZero,
                                       static_cast<float>(distPlotBounds.getRight() - 1), yZero),
                     zeroDash, 2, 0.9f);

    if (!snapshot.histCounts.empty())
    {
        float maxCount = 0.0f;
        for (float c : snapshot.histCounts)
        {
            if (c > maxCount) maxCount = c;
        }

        if (maxCount > 1e-4f)
        {
            const int nBins = static_cast<int>(snapshot.histCounts.size());
            const float hRange = std::max(15.0f, snapshot.histRangeUv);
            const float binStepUv = (2.0f * hRange) / static_cast<float>(nBins);
            const float maxBarW = static_cast<float>(distPlotBounds.getWidth() - 10);
            const float sqrtMax = std::sqrt(maxCount);

            for (int b = 0; b < nBins; ++b)
            {
                const float count = snapshot.histCounts[static_cast<size_t>(b)];
                if (count <= 1e-4f) continue;

                const float uvLow = -hRange + static_cast<float>(b) * binStepUv;
                const float uvHigh = uvLow + binStepUv;
                const float uvCenter = 0.5f * (uvLow + uvHigh);

                const float yTop = uvToY(uvHigh);
                const float yBot = uvToY(uvLow);
                const float barH = std::max(1.5f, (yBot - yTop) - 1.2f);
                // Square-root scaling makes both heavy noise bell & sparse red spike tail clearly visible
                const float barW = (std::sqrt(count) / sqrtMax) * maxBarW;

                const bool aboveDet = (uvCenter >= snapshot.detectionThresholdUv);
                g.setColour(aboveDet ? juce::Colour(0xe6ff5252) : juce::Colour(0xd05b6678));
                g.fillRoundedRectangle(static_cast<float>(distPlotBounds.getX() + 3), yTop + 0.6f, barW, barH, 1.5f);
            }
        }
    }

    // Distribution footer label
    g.setColour(juce::Colour(0xff64748b));
    g.setFont(juce::Font(juce::FontOptions(10.0f)));
    g.drawText("Peak Distribution (shared uV)", distPlotBounds.getX(), distPlotBounds.getBottom() + 3,
               distPlotBounds.getWidth(), 14, juce::Justification::centred, false);

    // ================= CONTINUOUS SHARED DETECTION THRESHOLD LINE =================
    const float detY = uvToY(snapshot.detectionThresholdUv);
    g.setColour(hoveringThreshold || draggingThreshold ? juce::Colour(0xffff8a80) : juce::Colour(0xffff5252));
    const float detDash[2] = {6.0f, 4.0f};
    g.drawDashedLine(juce::Line<float>(static_cast<float>(tracePlotBounds.getX()), detY,
                                       static_cast<float>(distPlotBounds.getRight()), detY),
                     detDash, 2, (hoveringThreshold || draggingThreshold) ? 2.0f : 1.5f);

    // Draggable threshold handle pill on the seam between the two plots
    const float seamX = 0.5f * static_cast<float>(tracePlotBounds.getRight() + distPlotBounds.getX());
    const juce::Rectangle<float> pill(seamX - 38.0f, detY - 10.5f, 76.0f, 21.0f);
    g.setColour(juce::Colour(0xff3a1c20));
    g.fillRoundedRectangle(pill, 10.5f);
    g.setColour(hoveringThreshold || draggingThreshold ? juce::Colour(0xffff8a80) : juce::Colour(0xffff5252));
    g.drawRoundedRectangle(pill, 10.5f, 1.2f);
    g.setColour(juce::Colour(0xffffcdd2));
    g.setFont(juce::Font(juce::FontOptions(10.0f, juce::Font::bold)));
    g.drawText("+" + juce::String(snapshot.detectionThresholdUv, 0) + " uV", pill.toNearestInt(),
               juce::Justification::centred, false);

    // ================= COMPACT BOTTOM STRIP =================
    g.setColour(juce::Colour(0xff262c36));
    g.drawHorizontalLine(bottomStripBounds.getY(),
                         static_cast<float>(mainCardBounds.getX() + 12),
                         static_cast<float>(mainCardBounds.getRight() - 12));

    const int bx = mainCardBounds.getX() + 16;
    const int by = bottomStripBounds.getY() + 6;
    const int bh = bottomStripBounds.getHeight() - 6;

    const juce::Colour snrCol = (snapshot.snrRatio >= 3.0f)
                                    ? juce::Colour(0xff81c784)
                                    : ((snapshot.snrRatio >= 2.0f) ? juce::Colour(0xffffb74d) : juce::Colour(0xff94a3b8));

    g.setColour(juce::Colour(0xff94a3b8));
    g.setFont(juce::Font(juce::FontOptions(11.0f, juce::Font::bold)));
    g.drawText("SNR", bx, by, 32, bh, juce::Justification::centredLeft, false);

    g.setColour(snrCol);
    g.setFont(juce::Font(juce::FontOptions(22.0f, juce::Font::bold)));
    const juce::String snrStr = (snapshot.noiseMadUv > 0.1f) ? (juce::String(snapshot.snrRatio, 1) + "x") : "--";
    g.drawText(snrStr, bx + 34, by - 2, 68, bh, juce::Justification::centredLeft, false);

    g.setColour(snrCol.withAlpha(0.85f));
    g.setFont(juce::Font(juce::FontOptions(12.0f, juce::Font::bold)));
    const juce::String dbStr = (snapshot.noiseMadUv > 0.1f) ? ("(" + juce::String(snapshot.snrDb, 1) + " dB)") : "";
    g.drawText(dbStr, bx + 102, by, 72, bh, juce::Justification::centredLeft, false);

    g.setColour(juce::Colour(0xffcbd5e1));
    g.setFont(juce::Font(juce::FontOptions(11.5f)));
    const juce::String stats = "Noise (MAD): " + juce::String(snapshot.noiseMadUv, 1) + " uV"
                               + "   |   Spike Peak: " + juce::String(snapshot.spikePeakUv, 1) + " uV"
                               + "   |   Rate: " + juce::String(snapshot.spikeRateHz, 1) + " Hz"
                               + "   |   Drag red line for Det, scroll to zoom Y";
    const int statsMaxW = std::max(100, distPlotBounds.getX() - (bx + 186));
    g.drawText(stats, bx + 184, by, statsMaxW, bh, juce::Justification::centredLeft, true);
}
