// LfpLatencySpectrogramPanel.cpp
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

#include "LfpLatencySpectrogramPanel.h"
#include "LfpLatencyProcessorVisualizerContentComponent.h"
#include <algorithm>
#include <array>
#include <cmath>

namespace
{
constexpr int kToolbarHeight = 26;
constexpr int kPlotPadding = 6;
constexpr int kYAxisWidth = 56;
constexpr int kColorbarWidth = 44;
constexpr int kXAxisHeight = 22;
constexpr int kAuxBarTopGap = 5;
constexpr int kAuxRowHeight = 16;
constexpr int kAuxRowGap = 2;

juce::String formatAxisValue(float value)
{
    if (std::abs(value) >= 100.0f || std::abs(value - std::round(value)) < 0.05f)
    {
        return juce::String(static_cast<int>(std::lround(value)));
    }
    return juce::String(value, 1);
}

juce::String formatAuxValue(float value)
{
    if (!std::isfinite(value))
    {
        return "--";
    }
    const float absV = std::abs(value);
    if (absV >= 1000.0f)
    {
        return juce::String(static_cast<int>(std::lround(value)));
    }
    if (absV >= 100.0f)
    {
        return juce::String(value, 1);
    }
    if (absV >= 10.0f)
    {
        return juce::String(value, 1);
    }
    return juce::String(value, 2);
}

bool auxSnapshotsEqual(const std::vector<AuxChannelRowSnapshot> &a, const std::vector<AuxChannelRowSnapshot> &b)
{
    if (a.size() != b.size())
    {
        return false;
    }
    for (size_t i = 0; i < a.size(); ++i)
    {
        const auto &ra = a[i];
        const auto &rb = b[i];
        if (ra.index != rb.index ||
            ra.resolvedName != rb.resolvedName ||
            ra.config.channelIndex != rb.config.channelIndex ||
            ra.config.visible != rb.config.visible ||
            ra.config.colorMapId != rb.config.colorMapId ||
            ra.config.units != rb.config.units ||
            std::abs(ra.config.minValue - rb.config.minValue) > 1e-6f ||
            std::abs(ra.config.maxValue - rb.config.maxValue) > 1e-6f ||
            std::abs(ra.config.offset - rb.config.offset) > 1e-6f ||
            std::abs(ra.config.scale - rb.config.scale) > 1e-6f ||
            ra.values.size() != rb.values.size())
        {
            return false;
        }
        for (size_t j = 0; j < ra.values.size(); ++j)
        {
            const float va = ra.values[j];
            const float vb = rb.values[j];
            const bool aFinite = std::isfinite(va);
            const bool bFinite = std::isfinite(vb);
            if (aFinite != bFinite)
            {
                return false;
            }
            if (aFinite && std::abs(va - vb) > 1e-5f)
            {
                return false;
            }
        }
    }
    return true;
}
} // namespace

LfpLatencySpectrogramPanel::LfpLatencySpectrogramPanel(LfpLatencyProcessorVisualizerContentComponent *contentPtr)
    : content(*contentPtr)
{
    spectrogram = std::make_unique<LfpLatencySpectrogram>();

    auxChannelsButton = std::make_unique<TextButton>("Aux");
    auxChannelsButton->setColour(TextButton::buttonColourId, juce::Colour(0xff2c303a));
    auxChannelsButton->setColour(TextButton::textColourOffId, juce::Colour(0xffe8ecf2));
    auxChannelsButton->setTooltip("Configure auxiliary data channel bars (e.g., stimulus intensity, temperature)");
    auxChannelsButton->onClick = [this]()
    {
        if (onAuxChannelsClicked)
        {
            onAuxChannelsClicked();
        }
    };

    colorMapComboBox = std::make_unique<ComboBox>("ColorMapComboBox");
    colorMapComboBox->setEditableText(false);
    colorMapComboBox->setJustificationType(Justification::centredLeft);
    colorMapComboBox->addItem("WHOT", kWhot);
    colorMapComboBox->addItem("BHOT", kBhot);
    colorMapComboBox->addItem("Gray (Dark)", kGrayDark);
    colorMapComboBox->addItem("Gray (Light)", kGrayLight);
    colorMapComboBox->addItem("Waterfall Lines", kLines);
    colorMapComboBox->addItem("Viridis", kViridis);
    colorMapComboBox->addItem("Inferno", kInferno);
    colorMapComboBox->addItem("Inferno + Thresh", kInfernoThreshold);
    colorMapComboBox->setSelectedId(kWhot, juce::dontSendNotification);
    colorMapComboBox->setColour(ComboBox::backgroundColourId, juce::Colour(0xff2c303a));
    colorMapComboBox->setColour(ComboBox::textColourId, juce::Colour(0xffe8ecf2));
    colorMapComboBox->setColour(ComboBox::outlineColourId, juce::Colour(0xff4a4f59));
    colorMapComboBox->onChange = [this]()
    {
        if (onColorMapChanged)
        {
            onColorMapChanged(colorMapComboBox->getSelectedId());
        }
        repaint();
    };

    autoContrastButton = std::make_unique<TextButton>("Auto");
    autoContrastButton->setColour(TextButton::buttonColourId, juce::Colour(0xff2c303a));
    autoContrastButton->setColour(TextButton::textColourOffId, juce::Colour(0xffe8ecf2));
    autoContrastButton->onClick = [this]()
    {
        if (onAutoContrastClicked)
        {
            onAutoContrastClicked();
        }
    };

    resetViewButton = std::make_unique<TextButton>("Reset");
    resetViewButton->setColour(TextButton::buttonColourId, juce::Colour(0xff2c303a));
    resetViewButton->setColour(TextButton::textColourOffId, juce::Colour(0xffe8ecf2));
    resetViewButton->onClick = [this]()
    {
        if (onResetViewClicked)
        {
            onResetViewClicked();
        }
    };

    addAndMakeVisible(spectrogram.get());
    addAndMakeVisible(auxChannelsButton.get());
    addAndMakeVisible(colorMapComboBox.get());
    addAndMakeVisible(autoContrastButton.get());
    addAndMakeVisible(resetViewButton.get());
}

int LfpLatencySpectrogramPanel::getAuxBarHeight() const
{
    if (!showAuxBar || auxRows.empty())
    {
        return 0;
    }
    const int n = static_cast<int>(auxRows.size());
    return kAuxBarTopGap + n * kAuxRowHeight + (n - 1) * kAuxRowGap;
}

void LfpLatencySpectrogramPanel::resized()
{
    auto area = getLocalBounds();
    auto toolbar = area.removeFromTop(kToolbarHeight);
    toolbar.reduce(6, 3);

    resetViewButton->setBounds(toolbar.removeFromRight(44));
    toolbar.removeFromRight(4);
    autoContrastButton->setBounds(toolbar.removeFromRight(40));
    toolbar.removeFromRight(4);
    colorMapComboBox->setBounds(toolbar.removeFromRight(118));
    toolbar.removeFromRight(4);
    if (auxChannelsButton)
    {
        auxChannelsButton->setBounds(toolbar.removeFromRight(52));
    }

    const int auxBarH = getAuxBarHeight();
    area.reduce(kPlotPadding, kPlotPadding);
    area.removeFromLeft(kYAxisWidth);
    area.removeFromRight(kColorbarWidth);
    area.removeFromBottom(kXAxisHeight + auxBarH);

    if (spectrogram)
    {
        spectrogram->setBounds(area);
    }
}

void LfpLatencySpectrogramPanel::paint(Graphics &g)
{
    const auto bounds = getLocalBounds().toFloat();
    g.setColour(juce::Colour(0xff23262d));
    g.fillRoundedRectangle(bounds, 4.0f);
    g.setColour(juce::Colour(0xff3d424d));
    g.drawRoundedRectangle(bounds.reduced(0.5f), 4.0f, 1.0f);

    // Top mini-toolbar separator
    g.setColour(juce::Colour(0xff3d424d));
    g.drawHorizontalLine(kToolbarHeight, 1.0f, bounds.getWidth() - 1.0f);

    // Trigger LED
    const bool ledLit = (juce::Time::getMillisecondCounterHiRes() - lastTriggerMs) < 250.0;
    g.setColour(ledLit ? juce::Colour(0xff4caf50) : juce::Colour(0xff454b54));
    g.fillEllipse(10.0f, 9.0f, 8.0f, 8.0f);
    g.setColour(juce::Colour(0xff14161a));
    g.drawEllipse(10.0f, 9.0f, 8.0f, 8.0f, 0.8f);

    // Sweep number
    g.setColour(juce::Colour(0xffe8ecf2));
    g.setFont(juce::Font(juce::FontOptions(12.0f)));
    g.drawText("Sweep #" + juce::String(currentSweepNumber),
               23,
               3,
               72,
               kToolbarHeight - 6,
               juce::Justification::centredLeft,
               true);

    // Spike Hit/Miss pill
    juce::String statusText = "Idle";
    juce::Colour pillBg(0xff2d313a);
    juce::Colour pillBorder(0xff454b54);
    juce::Colour pillText(0xff9aa3b2);

    if (hasActiveOrTrackedSpike && hasSpikeTrial)
    {
        if (lastSpikeHit)
        {
            statusText = "SPIKE HIT";
            pillBg = juce::Colour(0xff1b3b24);
            pillBorder = juce::Colour(0xff4caf50);
            pillText = juce::Colour(0xff81c784);
        }
        else
        {
            statusText = "MISS";
            pillBg = juce::Colour(0xff3d2024);
            pillBorder = juce::Colour(0xffe57373);
            pillText = juce::Colour(0xffef9a9a);
        }
    }

    const juce::Rectangle<float> pillRect(98.0f, 4.0f, 68.0f, 18.0f);
    g.setColour(pillBg);
    g.fillRoundedRectangle(pillRect, 4.0f);
    g.setColour(pillBorder);
    g.drawRoundedRectangle(pillRect, 4.0f, 1.0f);
    g.setColour(pillText);
    g.setFont(juce::Font(juce::FontOptions(10.5f, juce::Font::bold)));
    g.drawText(statusText, pillRect, juce::Justification::centred, false);

    if (!spectrogram)
    {
        return;
    }

    const auto plot = spectrogram->getBounds();
    if (plot.isEmpty())
    {
        return;
    }

    // Plot border
    g.setColour(juce::Colour(0xff3d424d));
    g.drawRect(plot.expanded(1), 1);

    // Left Y-axis ticks & labels (ms)
    const double sr = (spectrogram->getCachedSampleRate() > 0.0) ? spectrogram->getCachedSampleRate() : 30000.0;
    const int startSample = spectrogram->getCachedStartSample();
    const int visibleSamples = spectrogram->getCachedVisibleSamples();
    const double startMs = (static_cast<double>(startSample) * 1000.0) / sr;
    const double visibleSpanMs = (static_cast<double>(visibleSamples) * 1000.0) / sr;
    const double endMs = startMs + visibleSpanMs;
    const double stepMs = chooseNiceTickStepMs(visibleSpanMs, plot.getHeight());

    g.setFont(juce::Font(juce::FontOptions(10.5f)));
    if (stepMs > 0.0)
    {
        const double firstTickMs = std::ceil(startMs / stepMs) * stepMs;
        for (double tickMs = firstTickMs; tickMs <= endMs + 1e-6; tickMs += stepMs)
        {
            const float samplePos = static_cast<float>((tickMs * sr) / 1000.0);
            const float y = static_cast<float>(plot.getY()) + spectrogram->sampleToY(samplePos);
            if (y < static_cast<float>(plot.getY() - 1) || y > static_cast<float>(plot.getBottom() + 1))
            {
                continue;
            }

            const int yi = static_cast<int>(std::lround(y));
            g.setColour(juce::Colour(0xff7d8594));
            g.drawHorizontalLine(yi, static_cast<float>(plot.getX() - 4), static_cast<float>(plot.getX()));

            const juce::String tickLabel = (std::abs(tickMs - std::round(tickMs)) < 1e-3)
                                               ? juce::String(static_cast<int>(std::lround(tickMs)))
                                               : juce::String(tickMs, 1);
            g.setColour(juce::Colour(0xffb8c0cc));
            g.drawText(tickLabel + " ms",
                       4,
                       yi - 7,
                       std::max(0, plot.getX() - 10),
                       14,
                       juce::Justification::centredRight,
                       false);
        }
    }

    const int auxBarH = getAuxBarHeight();

    if (auxBarH == 0)
    {
        g.setColour(juce::Colour(0xff8e96a4));
        g.setFont(juce::Font(juce::FontOptions(10.0f)));
        g.drawText("ms",
                   4,
                   plot.getBottom() + 3,
                   std::max(0, plot.getX() - 10),
                   14,
                   juce::Justification::centredRight,
                   false);
    }

    const int tracksToDisplay = std::max(1, spectrogram->getTracksToDisplay());

    // Auxiliary data channel grid bar (values at time of stimulation)
    if (auxBarH > 0)
    {
        const int imgW = std::max(1, spectrogram->getImageWidth());
        const int pixelsPerTrack = std::max(1, imgW / tracksToDisplay);
        const float plotW = static_cast<float>(plot.getWidth());

        for (size_t rowIdx = 0; rowIdx < auxRows.size(); ++rowIdx)
        {
            const auto &row = auxRows[rowIdx];
            const auto gridRect = getAuxRowGridBounds(static_cast<int>(rowIdx));
            const auto labelRect = getAuxRowLabelBounds(static_cast<int>(rowIdx));

            // Left channel label
            g.setFont(juce::Font(juce::FontOptions(10.0f)));
            g.setColour((hoveringAuxLabel && hoveredAuxRow == static_cast<int>(rowIdx))
                            ? juce::Colour(0xffffffff)
                            : juce::Colour(0xffc8d0dc));
            g.drawText(row.resolvedName,
                       labelRect,
                       juce::Justification::centredRight,
                       true);

            // Grid row background
            g.setColour(juce::Colour(0xff1a1d24));
            g.fillRect(gridRect);

            const float minV = row.config.minValue;
            const float span = std::max(1e-6f, row.config.maxValue - minV);

            for (int age = 0; age < tracksToDisplay; ++age)
            {
                const float imgLeft = static_cast<float>(imgW - (age + 1) * pixelsPerTrack);
                const float imgRight = static_cast<float>(imgW - age * pixelsPerTrack);
                const float x0 = static_cast<float>(gridRect.getX()) + (imgLeft / static_cast<float>(imgW)) * plotW;
                const float x1 = static_cast<float>(gridRect.getX()) + (imgRight / static_cast<float>(imgW)) * plotW;
                const float cellW = std::max(1.0f, x1 - x0);

                if (age < static_cast<int>(row.values.size()) && std::isfinite(row.values[static_cast<size_t>(age)]))
                {
                    const float norm = std::clamp((row.values[static_cast<size_t>(age)] - minV) / span, 0.0f, 1.0f);
                    g.setColour(sampleAuxColorMap(row.config.colorMapId, norm));
                    g.fillRect(x0, static_cast<float>(gridRect.getY()), cellW, static_cast<float>(gridRect.getHeight()));
                }

                if (age > 0 && cellW >= 3.0f)
                {
                    g.setColour(juce::Colour(0x4414161a));
                    g.drawVerticalLine(static_cast<int>(std::lround(x1)),
                                       static_cast<float>(gridRect.getY()),
                                       static_cast<float>(gridRect.getBottom()));
                }
            }

            // Row border
            g.setColour(juce::Colour(0xff3d424d));
            g.drawRect(gridRect, 1);

            // Right-hand latest value readout
            const int valX = gridRect.getRight() + 5;
            const int valW = std::max(16, getWidth() - valX - 3);
            const juce::String unitSuffix = row.config.units.isNotEmpty() ? (" " + row.config.units) : juce::String();
            const juce::String latestText = std::isfinite(row.latestValue)
                                                ? (formatAuxValue(row.latestValue) + unitSuffix)
                                                : juce::String("--");
            g.setFont(juce::Font(juce::FontOptions(9.5f)));
            g.setColour(std::isfinite(row.latestValue) ? juce::Colour(0xffd0d6e0) : juce::Colour(0xff7d8594));
            g.drawText(latestText,
                       valX,
                       gridRect.getY(),
                       valW,
                       gridRect.getHeight(),
                       juce::Justification::centredLeft,
                       true);
        }

        // Hover cell highlight and readout pill
        if (hoveredAuxRow >= 0 &&
            hoveredAuxRow < static_cast<int>(auxRows.size()) &&
            hoveredAuxTrackAge >= 0 &&
            hoveredAuxTrackAge < tracksToDisplay)
        {
            const auto &row = auxRows[static_cast<size_t>(hoveredAuxRow)];
            const auto gridRect = getAuxRowGridBounds(hoveredAuxRow);
            const float imgLeft = static_cast<float>(imgW - (hoveredAuxTrackAge + 1) * pixelsPerTrack);
            const float imgRight = static_cast<float>(imgW - hoveredAuxTrackAge * pixelsPerTrack);
            const float x0 = static_cast<float>(gridRect.getX()) + (imgLeft / static_cast<float>(imgW)) * plotW;
            const float x1 = static_cast<float>(gridRect.getX()) + (imgRight / static_cast<float>(imgW)) * plotW;

            g.setColour(juce::Colours::white);
            g.drawRect(juce::Rectangle<float>(x0, static_cast<float>(gridRect.getY()), std::max(2.0f, x1 - x0), static_cast<float>(gridRect.getHeight())), 1.2f);

            const float cellVal = (hoveredAuxTrackAge < static_cast<int>(row.values.size()))
                                      ? row.values[static_cast<size_t>(hoveredAuxTrackAge)]
                                      : std::numeric_limits<float>::quiet_NaN();
            const juce::String sweepText = (hoveredAuxTrackAge == 0)
                                               ? "Now"
                                               : ("-" + juce::String(hoveredAuxTrackAge));
            const juce::String unitSuffix = row.config.units.isNotEmpty() ? (" " + row.config.units) : juce::String();
            const juce::String valStr = std::isfinite(cellVal)
                                            ? (formatAuxValue(cellVal) + unitSuffix)
                                            : juce::String("--");
            const juce::String tipText = row.resolvedName + " (" + sweepText + "): " +
                                         valStr +
                                         "  [" + formatAuxValue(row.config.minValue) + ".." +
                                         formatAuxValue(row.config.maxValue) + unitSuffix + "]";

            const juce::Font tipFont(juce::FontOptions(10.5f));
            g.setFont(tipFont);
            const int tipW = std::min(plot.getWidth(), static_cast<int>(std::ceil(juce::GlyphArrangement::getStringWidth(tipFont, tipText))) + 14);
            const int tipH = 18;
            const int cellCenterX = static_cast<int>(std::lround(0.5f * (x0 + x1)));
            const int tipX = std::clamp(cellCenterX - tipW / 2, plot.getX(), std::max(plot.getX(), plot.getRight() - tipW));
            const int tipY = std::max(kToolbarHeight + 4, gridRect.getY() - tipH - 3);

            const juce::Rectangle<float> tipRect(static_cast<float>(tipX),
                                                 static_cast<float>(tipY),
                                                 static_cast<float>(tipW),
                                                 static_cast<float>(tipH));
            g.setColour(juce::Colour(0xe61a1d24));
            g.fillRoundedRectangle(tipRect, 3.0f);
            g.setColour(juce::Colour(0xff6b7280));
            g.drawRoundedRectangle(tipRect, 3.0f, 1.0f);
            g.setColour(juce::Colour(0xffe8ecf2));
            g.drawText(tipText, tipRect, juce::Justification::centred, true);
        }
    }

    // Bottom X-axis sweep ticks
    struct SweepTick
    {
        int age;
        const char *label;
    };
    const bool isLinesMode = (content.getColorStyleComboBoxSelectedId() == kLines) || (tracksToDisplay <= 30);

    static constexpr std::array<SweepTick, 5> kFullTicks = {{
        {59, "-60"},
        {45, "-45"},
        {30, "-30"},
        {15, "-15"},
        {0, "Now"}
    }};
    static constexpr std::array<SweepTick, 3> kLinesTicks = {{
        {29, "-30"},
        {15, "-15"},
        {0, "Now"}
    }};

    const int axisTop = plot.getBottom() + auxBarH;
    g.setFont(juce::Font(juce::FontOptions(10.5f)));
    const SweepTick *ticksPtr = isLinesMode ? kLinesTicks.data() : kFullTicks.data();
    const size_t ticksCount = isLinesMode ? kLinesTicks.size() : kFullTicks.size();

    for (size_t i = 0; i < ticksCount; ++i)
    {
        const int age = ticksPtr[i].age;
        if (age >= tracksToDisplay)
        {
            continue;
        }
        const float x = static_cast<float>(plot.getX()) + spectrogram->trackAgeToXCenter(age);
        const int xi = static_cast<int>(std::lround(x));
        g.setColour(juce::Colour(0xff7d8594));
        g.drawVerticalLine(xi, static_cast<float>(axisTop), static_cast<float>(axisTop + 4));

        const int labelW = 30;
        const int labelX = std::clamp(xi - labelW / 2, plot.getX() - 12, plot.getRight() - labelW + 10);
        g.setColour(juce::Colour(0xffb8c0cc));
        g.drawText(ticksPtr[i].label,
                   labelX,
                   axisTop + 4,
                   labelW,
                   15,
                   juce::Justification::centred,
                   false);
    }

    // Right Colorbar
    const auto cb = getColorbarBounds();
    const int cbX = cb.getX();
    const int cbW = cb.getWidth();
    const int cbY = cb.getY();
    const int cbH = cb.getHeight();
    if (cbH > 0)
    {
        const float low = content.getLowImageThreshold();
        const float high = std::max(low + 1e-4f, content.getHighImageThreshold());
        const float det = content.getDetectionThreshold();
        const int colorId = content.getColorStyleComboBoxSelectedId();

        for (int py = 0; py < cbH; ++py)
        {
            const float norm = (cbH > 1) ? (1.0f - static_cast<float>(py) / static_cast<float>(cbH - 1)) : 0.0f;
            const float raw = low + norm * (high - low);
            g.setColour(sampleColorMap(colorId, norm, raw, det, high));
            g.fillRect(cbX, cbY + py, cbW, 1);
        }

        const bool cbActive = hoveringColorbar || draggingDetectionThreshold;
        g.setColour(cbActive ? juce::Colour(0xff6b7280) : juce::Colour(0xff4a4f59));
        g.drawRect(cbX, cbY, cbW, cbH, 1);

        // Selected unit's recent hit intensity marks (last N hits, faded oldest -> newest)
        if (selectedUnitGroupIndex >= 0 && !selectedUnitRecentHitPeaks.empty())
        {
            const juce::Colour unitColour = getSpikeGroupColour(selectedUnitGroupIndex);
            const size_t nHits = selectedUnitRecentHitPeaks.size();
            const float x1 = static_cast<float>(cbX + 1);
            const float x2 = static_cast<float>(cbX + cbW - 1);

            for (size_t i = 0; i < nHits; ++i)
            {
                const float peakUv = selectedUnitRecentHitPeaks[i];
                const float hitNorm = std::clamp((peakUv - low) / (high - low), 0.0f, 1.0f);
                const float hitY = static_cast<float>(cbY) + (1.0f - hitNorm) * static_cast<float>(cbH);
                const bool isLatest = (i + 1 == nHits);
                const float recency = (nHits > 1)
                                          ? (static_cast<float>(i) / static_cast<float>(nHits - 1))
                                          : 1.0f;
                const float alpha = isLatest ? 0.95f : (0.25f + 0.55f * recency);

                if (isLatest)
                {
                    g.setColour(juce::Colour(0xcc14161a));
                    g.drawLine(x1, hitY, x2, hitY, 3.0f);
                    g.setColour(unitColour.withAlpha(alpha));
                    g.drawLine(x1, hitY, x2, hitY, 1.8f);
                }
                else
                {
                    g.setColour(juce::Colour(0x6614161a));
                    g.drawLine(x1, hitY, x2, hitY, 2.0f);
                    g.setColour(unitColour.withAlpha(alpha));
                    g.drawLine(x1, hitY, x2, hitY, 1.1f);
                }
            }
        }

        const float detNorm = std::clamp((det - low) / (high - low), 0.0f, 1.0f);
        const float detY = static_cast<float>(cbY) + (1.0f - detNorm) * static_cast<float>(cbH);
        g.setColour(cbActive ? juce::Colour(0xff40f0ff) : juce::Colour(0xff00e5ff));
        g.drawLine(static_cast<float>(cbX - 2), detY, static_cast<float>(cbX + cbW + 2), detY, cbActive ? 2.2f : 1.5f);

        if (cbActive)
        {
            juce::Path leftHandle;
            leftHandle.addTriangle(static_cast<float>(cbX - 5), detY - 3.5f,
                                   static_cast<float>(cbX - 5), detY + 3.5f,
                                   static_cast<float>(cbX - 1), detY);
            g.fillPath(leftHandle);
        }

        const int labelX = cbX + cbW + 3;
        const int labelW = std::max(18, getWidth() - labelX - 2);
        g.setFont(juce::Font(juce::FontOptions(9.5f)));

        g.setColour(juce::Colour(0xffb8c0cc));
        g.drawText(formatAxisValue(high), labelX, cbY - 2, labelW, 12, juce::Justification::centredLeft, false);
        g.drawText(formatAxisValue(low), labelX, cbY + cbH - 10, labelW, 12, juce::Justification::centredLeft, false);

        if (cbH >= 36)
        {
            const int detLabelY = std::clamp(static_cast<int>(std::lround(detY)) - 6, cbY + 11, cbY + cbH - 22);
            g.setColour(cbActive ? juce::Colour(0xff40f0ff) : juce::Colour(0xff00e5ff));
            g.drawText(formatAxisValue(det), labelX, detLabelY, labelW, 12, juce::Justification::centredLeft, false);
        }
    }
}

juce::Rectangle<int> LfpLatencySpectrogramPanel::getColorbarBounds() const
{
    if (!spectrogram)
    {
        return {};
    }
    const auto plot = spectrogram->getBounds();
    if (plot.isEmpty())
    {
        return {};
    }
    return juce::Rectangle<int>(plot.getRight() + 5, plot.getY(), 14, plot.getHeight());
}

bool LfpLatencySpectrogramPanel::isPointOverColorbar(juce::Point<float> pos) const
{
    const auto cb = getColorbarBounds();
    if (cb.isEmpty())
    {
        return false;
    }
    const float hitLeft = static_cast<float>(cb.getX() - 4);
    const float hitRight = static_cast<float>(std::max(cb.getRight() + 4, getWidth() - 2));
    const float hitTop = static_cast<float>(cb.getY() - 6);
    const float hitBottom = static_cast<float>(cb.getBottom() + 6);
    return pos.x >= hitLeft && pos.x <= hitRight && pos.y >= hitTop && pos.y <= hitBottom;
}

void LfpLatencySpectrogramPanel::updateDetectionThresholdFromY(float y)
{
    const auto cb = getColorbarBounds();
    if (cb.getHeight() <= 0)
    {
        return;
    }

    const float low = content.getLowImageThreshold();
    const float high = std::max(low + 1e-4f, content.getHighImageThreshold());
    const float norm = std::clamp(1.0f - (y - static_cast<float>(cb.getY())) / static_cast<float>(cb.getHeight()), 0.0f, 1.0f);
    const float newDet = std::clamp(low + norm * (high - low), low, high);

    if (onDetectionThresholdChanged)
    {
        onDetectionThresholdChanged(newDet);
    }
    repaint();
}

juce::Rectangle<int> LfpLatencySpectrogramPanel::getAuxButtonBoundsInParent() const
{
    if (!auxChannelsButton)
    {
        return getBounds();
    }
    auto b = auxChannelsButton->getBounds();
    b.translate(getX(), getY());
    return b;
}

juce::Rectangle<int> LfpLatencySpectrogramPanel::getAuxRowGridBounds(int rowIndex) const
{
    if (!spectrogram || rowIndex < 0 || rowIndex >= static_cast<int>(auxRows.size()))
    {
        return {};
    }
    const auto plot = spectrogram->getBounds();
    if (plot.isEmpty())
    {
        return {};
    }
    const int y = plot.getBottom() + kAuxBarTopGap + rowIndex * (kAuxRowHeight + kAuxRowGap);
    return juce::Rectangle<int>(plot.getX(), y, plot.getWidth(), kAuxRowHeight);
}

juce::Rectangle<int> LfpLatencySpectrogramPanel::getAuxRowLabelBounds(int rowIndex) const
{
    const auto grid = getAuxRowGridBounds(rowIndex);
    if (grid.isEmpty())
    {
        return {};
    }
    return juce::Rectangle<int>(4, grid.getY(), std::max(0, grid.getX() - 10), grid.getHeight());
}

void LfpLatencySpectrogramPanel::updateAuxButtonAppearance()
{
    if (!auxChannelsButton)
    {
        return;
    }

    const int visibleCount = static_cast<int>(auxRows.size());
    juce::String text = "Aux";
    juce::Colour bg(0xff2c303a);

    if (totalAuxChannelCount > 0)
    {
        if (showAuxBar && visibleCount > 0)
        {
            text = "Aux (" + juce::String(visibleCount) + ")";
            bg = juce::Colour(0xff2d4356);
        }
        else
        {
            text = "Aux (0)";
            bg = juce::Colour(0xff2c303a);
        }
    }

    auxChannelsButton->setButtonText(text);
    auxChannelsButton->setColour(TextButton::buttonColourId, bg);
}

bool LfpLatencySpectrogramPanel::hitTestAuxGrid(juce::Point<float> pos, int &outRow, int &outTrackAge) const
{
    outRow = -1;
    outTrackAge = -1;
    if (!spectrogram || !showAuxBar || auxRows.empty())
    {
        return false;
    }

    const int tracksToDisplay = std::max(1, spectrogram->getTracksToDisplay());
    const int imgW = std::max(1, spectrogram->getImageWidth());
    const int pixelsPerTrack = std::max(1, imgW / tracksToDisplay);

    for (int r = 0; r < static_cast<int>(auxRows.size()); ++r)
    {
        const auto grid = getAuxRowGridBounds(r);
        if (grid.toFloat().contains(pos))
        {
            const float relX = (pos.x - static_cast<float>(grid.getX())) / static_cast<float>(std::max(1, grid.getWidth()));
            const float imgX = std::clamp(relX, 0.0f, 1.0f) * static_cast<float>(imgW);
            const int age = std::clamp(static_cast<int>(std::floor((static_cast<float>(imgW) - imgX) / static_cast<float>(pixelsPerTrack))),
                                       0,
                                       tracksToDisplay - 1);
            outRow = r;
            outTrackAge = age;
            return true;
        }
    }
    return false;
}

bool LfpLatencySpectrogramPanel::hitTestAuxLabel(juce::Point<float> pos, int &outRow) const
{
    outRow = -1;
    if (!showAuxBar || auxRows.empty())
    {
        return false;
    }
    for (int r = 0; r < static_cast<int>(auxRows.size()); ++r)
    {
        if (getAuxRowLabelBounds(r).toFloat().contains(pos))
        {
            outRow = r;
            return true;
        }
    }
    return false;
}

void LfpLatencySpectrogramPanel::mouseMove(const MouseEvent &e)
{
    const bool overCb = isPointOverColorbar(e.position);
    int nextAuxRow = -1;
    int nextAuxAge = -1;
    bool nextOverLabel = false;

    if (!overCb)
    {
        if (!hitTestAuxGrid(e.position, nextAuxRow, nextAuxAge))
        {
            nextOverLabel = hitTestAuxLabel(e.position, nextAuxRow);
        }
    }

    const bool changed = (overCb != hoveringColorbar) ||
                         (nextAuxRow != hoveredAuxRow) ||
                         (nextAuxAge != hoveredAuxTrackAge) ||
                         (nextOverLabel != hoveringAuxLabel);

    if (changed)
    {
        hoveringColorbar = overCb;
        hoveredAuxRow = nextAuxRow;
        hoveredAuxTrackAge = nextAuxAge;
        hoveringAuxLabel = nextOverLabel;

        if (hoveringColorbar)
        {
            setMouseCursor(juce::MouseCursor::UpDownResizeCursor);
        }
        else if (hoveringAuxLabel)
        {
            setMouseCursor(juce::MouseCursor::PointingHandCursor);
        }
        else
        {
            setMouseCursor(juce::MouseCursor::NormalCursor);
        }
        repaint();
    }
}

void LfpLatencySpectrogramPanel::mouseExit(const MouseEvent &)
{
    bool changed = false;
    if (hoveringColorbar && !draggingDetectionThreshold)
    {
        hoveringColorbar = false;
        changed = true;
    }
    if (hoveredAuxRow != -1 || hoveredAuxTrackAge != -1 || hoveringAuxLabel)
    {
        hoveredAuxRow = -1;
        hoveredAuxTrackAge = -1;
        hoveringAuxLabel = false;
        changed = true;
    }
    if (changed)
    {
        setMouseCursor(juce::MouseCursor::NormalCursor);
        repaint();
    }
}

void LfpLatencySpectrogramPanel::mouseDown(const MouseEvent &e)
{
    if (e.mods.isLeftButtonDown() && isPointOverColorbar(e.position))
    {
        draggingDetectionThreshold = true;
        hoveringColorbar = true;
        setMouseCursor(juce::MouseCursor::UpDownResizeCursor);
        updateDetectionThresholdFromY(e.position.y);
        return;
    }

    if (e.mods.isLeftButtonDown())
    {
        int row = -1;
        int age = -1;
        if (hitTestAuxLabel(e.position, row) ||
            (e.getNumberOfClicks() >= 2 && hitTestAuxGrid(e.position, row, age)))
        {
            if (onAuxChannelsClicked)
            {
                onAuxChannelsClicked();
            }
        }
    }
}

void LfpLatencySpectrogramPanel::mouseDrag(const MouseEvent &e)
{
    if (draggingDetectionThreshold)
    {
        updateDetectionThresholdFromY(e.position.y);
    }
}

void LfpLatencySpectrogramPanel::mouseUp(const MouseEvent &e)
{
    if (draggingDetectionThreshold)
    {
        draggingDetectionThreshold = false;
        hoveringColorbar = isPointOverColorbar(e.position);
        setMouseCursor(hoveringColorbar ? juce::MouseCursor::UpDownResizeCursor : juce::MouseCursor::NormalCursor);
        if (onThresholdInteractionFinished)
        {
            onThresholdInteractionFinished();
        }
        repaint();
    }
}

LfpLatencySpectrogram *LfpLatencySpectrogramPanel::getSpectrogram() const
{
    return spectrogram.get();
}

void LfpLatencySpectrogramPanel::updateSpectrogram(LfpLatencyProcessor &processor,
                                                   const LfpLatencyProcessorVisualizerContentComponent &visualizerContent)
{
    if (spectrogram)
    {
        spectrogram->update(processor, visualizerContent);
        currentSweepNumber = spectrogram->getCachedCurrentTrack();
    }

    bool needRepaint = false;

    int nextGroupIndex = -1;
    std::vector<float> nextPeaks;
    processor.getSelectedUnitRecentHitPeaks(kMaxColorbarHitMarks, nextGroupIndex, nextPeaks);
    if (nextGroupIndex != selectedUnitGroupIndex || nextPeaks != selectedUnitRecentHitPeaks)
    {
        selectedUnitGroupIndex = nextGroupIndex;
        selectedUnitRecentHitPeaks = std::move(nextPeaks);
        needRepaint = true;
    }

    const int tracksToDisplay = spectrogram ? std::max(1, spectrogram->getTracksToDisplay()) : tracksAmount;
    const bool nextShowAux = processor.getShowAuxChannelBar();
    const int nextTotalAux = processor.getAuxChannelCount();
    std::vector<AuxChannelRowSnapshot> nextAuxRows;
    if (nextShowAux)
    {
        nextAuxRows = processor.getAuxChannelSnapshots(tracksToDisplay, true);
    }

    const int prevBarH = getAuxBarHeight();
    const bool auxChanged = (nextShowAux != showAuxBar) ||
                            (nextTotalAux != totalAuxChannelCount) ||
                            !auxSnapshotsEqual(auxRows, nextAuxRows);

    if (auxChanged)
    {
        showAuxBar = nextShowAux;
        totalAuxChannelCount = nextTotalAux;
        auxRows = std::move(nextAuxRows);
        if (hoveredAuxRow >= static_cast<int>(auxRows.size()))
        {
            hoveredAuxRow = -1;
            hoveredAuxTrackAge = -1;
            hoveringAuxLabel = false;
        }
        updateAuxButtonAppearance();
        if (getAuxBarHeight() != prevBarH)
        {
            resized();
        }
        needRepaint = true;
    }

    if (needRepaint)
    {
        repaint();
    }
}

void LfpLatencySpectrogramPanel::notifyTriggerReceived(uint32_t sweepNumber)
{
    currentSweepNumber = sweepNumber;
    lastTriggerMs = juce::Time::getMillisecondCounterHiRes();
    repaint();
}

void LfpLatencySpectrogramPanel::setSpikeStatus(bool hasActiveOrTracked, bool hasTrial, bool lastHit)
{
    hasActiveOrTrackedSpike = hasActiveOrTracked;
    hasSpikeTrial = hasTrial;
    lastSpikeHit = lastHit;
    repaint();
}

void LfpLatencySpectrogramPanel::setSelectedColorMapId(int id, juce::NotificationType notification)
{
    if (colorMapComboBox)
    {
        colorMapComboBox->setSelectedId(id, notification);
    }
}

void LfpLatencySpectrogramPanel::setSearchBoxValue(double newValue, juce::NotificationType)
{
    cachedSearchBoxValue = newValue;
}

double LfpLatencySpectrogramPanel::getSearchBoxValue() const
{
    return cachedSearchBoxValue;
}

void LfpLatencySpectrogramPanel::changeSearchBoxValue(double deltaValue)
{
    cachedSearchBoxValue += deltaValue;
}

void LfpLatencySpectrogramPanel::setSearchBoxWidthValue(double newValue, juce::NotificationType)
{
    cachedSearchBoxWidth = newValue;
}

void LfpLatencySpectrogramPanel::spikeIndicatorTrue(bool spikeFound)
{
    hasActiveOrTrackedSpike = spikeFound;
    hasSpikeTrial = spikeFound;
    lastSpikeHit = spikeFound;
    repaint();
}

int LfpLatencySpectrogramPanel::getImageHeight() const
{
    return spectrogram ? spectrogram->getImageHeight() : SPECTROGRAM_HEIGHT;
}

int LfpLatencySpectrogramPanel::getImageWidth() const
{
    return spectrogram ? spectrogram->getImageWidth() : SPECTROGRAM_WIDTH;
}
