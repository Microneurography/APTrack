// LfpLatencySpectrogram.cpp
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

#include "LfpLatencySpectrogram.h"
#include "LfpLatencyProcessorVisualizerContentComponent.h"

namespace
{
constexpr float kBracketHandleHitTolerancePx = 7.0f;
constexpr float kRightEdgeHitZonePx = 44.0f;
} // namespace

LfpLatencySpectrogram::LfpLatencySpectrogram(int imageWidth, int imageHeight)
    : image(Image::RGB, std::max(1, imageWidth), std::max(1, imageHeight), true),
      bmap(tracksAmount, std::vector<float>(static_cast<size_t>(std::max(1, imageHeight)), 0.0f)),
      peakMap(tracksAmount, std::vector<float>(static_cast<size_t>(std::max(1, imageHeight)), 0.0f)),
      trackUnitHits(tracksAmount)
{
    paintAll(Colour(0xff14161a));
    setMouseCursor(juce::MouseCursor::CrosshairCursor);
}

int LfpLatencySpectrogram::getImageHeight() const
{
    return image.getHeight();
}

int LfpLatencySpectrogram::getImageWidth() const
{
    return image.getWidth();
}

const Image &LfpLatencySpectrogram::getImage() const
{
    return image;
}

void LfpLatencySpectrogram::paintAll(Colour colour)
{
    juce::Image::BitmapData bitmapData(image, juce::Image::BitmapData::writeOnly);
    const int w = getImageWidth();
    const int h = getImageHeight();
    for (int ii = 0; ii < w; ++ii)
    {
        for (int jj = 0; jj < h; ++jj)
        {
            bitmapData.setPixelColour(ii, jj, colour);
        }
    }
}

bool LfpLatencySpectrogram::findUnitColourForBin(int track,
                                                 int binStartSample,
                                                 int binEndSample,
                                                 float rawPeak,
                                                 juce::Colour &outColour) const
{
    if (track < 0 || static_cast<size_t>(track) >= trackUnitHits.size())
    {
        return false;
    }

    const auto &hits = trackUnitHits[static_cast<size_t>(track)];
    if (hits.empty())
    {
        return false;
    }

    const float binCenter = 0.5f * static_cast<float>(binStartSample + binEndSample - 1);
    const TrackUnitHit *bestHit = nullptr;
    float bestDist = 0.0f;

    for (const auto &hit : hits)
    {
        if (rawPeak < hit.threshold)
        {
            continue;
        }

        const int halfWin = std::max(1, hit.windowSize);
        const int winStart = hit.sampleLatency - halfWin;
        const int winEnd = hit.sampleLatency + halfWin;
        if (binEndSample <= winStart || binStartSample > winEnd)
        {
            continue;
        }

        const float dist = std::abs(binCenter - static_cast<float>(hit.sampleLatency));
        if (bestHit == nullptr ||
            dist < bestDist - 1e-3f ||
            (std::abs(dist - bestDist) <= 1e-3f &&
             ((hit.isActive && !bestHit->isActive) ||
              (hit.isActive == bestHit->isActive && hit.groupIndex < bestHit->groupIndex))))
        {
            bestHit = &hit;
            bestDist = dist;
        }
    }

    if (bestHit == nullptr)
    {
        return false;
    }

    outColour = getSpikeGroupColour(bestHit->groupIndex);
    return true;
}

void LfpLatencySpectrogram::renderTrack(LfpLatencyProcessor &processor,
                                        int track,
                                        int drawImageWidth,
                                        int drawImageHeight,
                                        int pixelsPerTrack,
                                        juce::Image::BitmapData *bitmapData)
{
    if (track < 0 || track >= tracksAmount)
    {
        return;
    }

    const int drawRightHandEdge = drawImageWidth - track * pixelsPerTrack;
    const size_t trackIdx = static_cast<size_t>(track);
    auto &trackBmap = bmap[trackIdx];
    auto &trackPeak = peakMap[trackIdx];
    const size_t heightSize = static_cast<size_t>(std::max(1, drawImageHeight));
    if (trackBmap.size() < heightSize)
    {
        trackBmap.resize(heightSize, 0.0f);
    }
    if (trackPeak.size() < heightSize)
    {
        trackPeak.resize(heightSize, 0.0f);
    }

    int imageLinePoint = 0;
    const float *dataToPrint = processor.getdataCacheRow(track);

    if (dataToPrint != nullptr)
    {
        float lastWindowPeak = 0.0f;
        int windowSampleCount = 0;

        for (int ii = cachedStartSample; ii < DATA_CACHE_SIZE_SAMPLES; ++ii)
        {
            const float sample = dataToPrint[ii];
            if (sample > lastWindowPeak)
            {
                lastWindowPeak = sample;
            }

            ++windowSampleCount;

            if (windowSampleCount >= cachedSpw)
            {
                if (imageLinePoint >= drawImageHeight)
                {
                    break;
                }

                const float wLevel = std::clamp(
                    jmap(lastWindowPeak, cachedLowThresh, cachedHighThresh, 0.0f, 1.0f),
                    0.0f,
                    1.0f);
                trackBmap[static_cast<size_t>(imageLinePoint)] = wLevel;
                trackPeak[static_cast<size_t>(imageLinePoint)] = lastWindowPeak;

                if (bitmapData != nullptr)
                {
                    const int binStart = cachedStartSample + imageLinePoint * cachedSpw;
                    const int binEnd = binStart + cachedSpw;
                    juce::Colour col;
                    if (!findUnitColourForBin(track, binStart, binEnd, lastWindowPeak, col))
                    {
                        col = sampleColorMap(cachedColorMap,
                                             wLevel,
                                             lastWindowPeak,
                                             cachedDetThresh,
                                             cachedHighThresh);
                    }
                    const int y = drawImageHeight - imageLinePoint - 1;
                    if (y >= 0 && y < drawImageHeight)
                    {
                        for (int jj = 0; jj < pixelsPerTrack; ++jj)
                        {
                            const int x = drawRightHandEdge - jj - 1;
                            if (x >= 0 && x < drawImageWidth)
                            {
                                bitmapData->setPixelColour(x, y, col);
                            }
                        }
                    }
                }

                ++imageLinePoint;
                lastWindowPeak = 0.0f;
                windowSampleCount = 0;
            }
        }
    }

    const juce::Colour clearColour = (bitmapData != nullptr)
                                         ? sampleColorMap(cachedColorMap, 0.0f, 0.0f, cachedDetThresh, cachedHighThresh)
                                         : juce::Colour(0xff14161a);
    while (imageLinePoint < drawImageHeight)
    {
        trackBmap[static_cast<size_t>(imageLinePoint)] = 0.0f;
        trackPeak[static_cast<size_t>(imageLinePoint)] = 0.0f;

        if (bitmapData != nullptr)
        {
            const int y = drawImageHeight - imageLinePoint - 1;
            if (y >= 0 && y < drawImageHeight)
            {
                for (int jj = 0; jj < pixelsPerTrack; ++jj)
                {
                    const int x = drawRightHandEdge - jj - 1;
                    if (x >= 0 && x < drawImageWidth)
                    {
                        bitmapData->setPixelColour(x, y, clearColour);
                    }
                }
            }
        }

        ++imageLinePoint;
    }
}

void LfpLatencySpectrogram::renderLinesOverlay(int drawImageWidth, int drawImageHeight, int pixelsPerTrack)
{
    juce::Graphics g(image);
    g.fillAll(juce::Colour(0xff14161a));

    const float detectionThresholdScaled = std::clamp(
        jmap(cachedDetThresh, cachedLowThresh, cachedHighThresh, 0.0f, 1.0f),
        0.0f,
        1.0f);

    for (int x = 0; x < cachedTracksToDisplay; ++x)
    {
        const float leftEdge = static_cast<float>(drawImageWidth - (x + 1) * pixelsPerTrack);
        const float rightEdge = static_cast<float>(drawImageWidth - x * pixelsPerTrack);
        const float baseX = rightEdge - 0.5f;

        g.setColour(juce::Colours::white.withAlpha(0.12f));
        g.drawLine(baseX, 0.0f, baseX, static_cast<float>(drawImageHeight), 0.7f);

        juce::Path wavePath;
        juce::Path highlightPath;
        wavePath.startNewSubPath(baseX, static_cast<float>(drawImageHeight));

        const auto &trackBmap = bmap[static_cast<size_t>(x)];
        const auto &trackPeak = peakMap[static_cast<size_t>(x)];
        for (int y = 0; y < drawImageHeight; ++y)
        {
            const float level = trackBmap[static_cast<size_t>(y)];
            const float curX = leftEdge + (1.0f - level) * static_cast<float>(pixelsPerTrack);
            const float curY = static_cast<float>(drawImageHeight - y - 1) + 0.5f;
            wavePath.lineTo(curX, curY);

            const int binStart = cachedStartSample + y * cachedSpw;
            const int binEnd = binStart + cachedSpw;
            juce::Colour unitCol;
            if (findUnitColourForBin(x, binStart, binEnd, trackPeak[static_cast<size_t>(y)], unitCol))
            {
                g.setColour(unitCol);
                g.drawLine(leftEdge, curY, rightEdge, curY, 0.9f);
            }
            else if (level > detectionThresholdScaled)
            {
                highlightPath.startNewSubPath(leftEdge, curY);
                highlightPath.lineTo(rightEdge, curY);
            }
        }

        if (!highlightPath.isEmpty())
        {
            g.setColour(juce::Colours::red);
            g.strokePath(highlightPath, juce::PathStrokeType(0.6f));
        }

        g.setColour(juce::Colours::white);
        g.strokePath(wavePath, juce::PathStrokeType(0.9f));
    }

    const float track0Left = static_cast<float>(drawImageWidth - pixelsPerTrack);
    const float refX = track0Left + (1.0f - detectionThresholdScaled) * static_cast<float>(pixelsPerTrack);
    g.setColour(juce::Colours::green);
    g.drawLine(refX, 0.0f, refX, static_cast<float>(drawImageHeight), 1.0f);
}

void LfpLatencySpectrogram::update(LfpLatencyProcessor &processor, const LfpLatencyProcessorVisualizerContentComponent &content)
{
    cachedColorMap = content.getColorStyleComboBoxSelectedId();
    cachedTracksToDisplay = (cachedColorMap == kLines) ? std::max(tracksAmount / 2, 1) : tracksAmount;
    cachedCurrentTrack = processor.getCurrentTrack();
    const int pubSample = processor.getPublishedCurrentSample();

    double sr = 30000.0;
    auto streams = processor.getDataStreams();
    if (!streams.isEmpty() && streams[0]->getSampleRate() > 0.0)
    {
        sr = streams[0]->getSampleRate();
    }
    cachedSampleRate = sr;

    cachedStartSample = std::clamp(content.getStartingSample(), 0, DATA_CACHE_SIZE_SAMPLES - 1);
    cachedSpw = std::max(1, content.getSubsamplesPerWindow());
    cachedLowThresh = content.getLowImageThreshold();
    cachedHighThresh = std::max(cachedLowThresh + 1e-4f, content.getHighImageThreshold());
    cachedDetThresh = content.getDetectionThreshold();
    cachedSearchLatency = content.getSearchBoxSampleLocation();
    cachedSearchHalfWidth = std::max(1, content.getSearchBoxWidth());
    cachedArtifactBlankingMs = processor.getArtifactBlankingMs();
    cachedOverlays = processor.getSpikeGroupOverlays(cachedTracksToDisplay);

    std::vector<std::vector<TrackUnitHit>> newTrackUnitHits(static_cast<size_t>(tracksAmount));
    for (const auto &group : cachedOverlays)
    {
        for (const auto &pt : group.recentPoints)
        {
            if (pt.trackAge >= 0 && pt.trackAge < tracksAmount)
            {
                newTrackUnitHits[static_cast<size_t>(pt.trackAge)].push_back({pt.sampleLatency,
                                                                              std::max(1, pt.windowSize),
                                                                              pt.threshold,
                                                                              group.groupIndex,
                                                                              group.isActive});
            }
        }
    }

    const bool sizeChanged = (trackUnitHits.size() != newTrackUnitHits.size());
    const bool track0HitsChanged = sizeChanged || (trackUnitHits[0] != newTrackUnitHits[0]);
    bool olderTrackHitsChanged = sizeChanged;
    if (!olderTrackHitsChanged)
    {
        for (size_t t = 1; t < newTrackUnitHits.size(); ++t)
        {
            if (trackUnitHits[t] != newTrackUnitHits[t])
            {
                olderTrackHitsChanged = true;
                break;
            }
        }
    }
    trackUnitHits = std::move(newTrackUnitHits);

    const bool viewParamsUnchanged =
        (cachedStartSample == lastStartSample) &&
        (cachedSpw == lastSpw) &&
        (cachedLowThresh == lastLowThresh) &&
        (cachedHighThresh == lastHighThresh) &&
        (cachedDetThresh == lastDetThresh) &&
        (cachedColorMap == lastColorMap);

    if (hasRenderedOnce &&
        cachedCurrentTrack == lastTrack &&
        pubSample == lastSample &&
        viewParamsUnchanged &&
        !track0HitsChanged &&
        !olderTrackHitsChanged)
    {
        return;
    }

    const int drawImageHeight = getImageHeight();
    const int drawImageWidth = getImageWidth();
    const int pixelsPerTrack = std::max(1, drawImageWidth / std::max(1, cachedTracksToDisplay));

    if (cachedColorMap == kLines)
    {
        for (int track = 0; track < cachedTracksToDisplay; ++track)
        {
            renderTrack(processor, track, drawImageWidth, drawImageHeight, pixelsPerTrack, nullptr);
        }
        renderLinesOverlay(drawImageWidth, drawImageHeight, pixelsPerTrack);
    }
    else if (hasRenderedOnce &&
             cachedCurrentTrack == lastTrack &&
             viewParamsUnchanged &&
             !olderTrackHitsChanged)
    {
        juce::Image::BitmapData bitmapData(image, juce::Image::BitmapData::writeOnly);
        renderTrack(processor, 0, drawImageWidth, drawImageHeight, pixelsPerTrack, &bitmapData);
    }
    else
    {
        juce::Image::BitmapData bitmapData(image, juce::Image::BitmapData::writeOnly);
        for (int track = 0; track < cachedTracksToDisplay; ++track)
        {
            renderTrack(processor, track, drawImageWidth, drawImageHeight, pixelsPerTrack, &bitmapData);
        }
    }

    hasRenderedOnce = true;
    lastTrack = cachedCurrentTrack;
    lastSample = pubSample;
    lastStartSample = cachedStartSample;
    lastSpw = cachedSpw;
    lastLowThresh = cachedLowThresh;
    lastHighThresh = cachedHighThresh;
    lastDetThresh = cachedDetThresh;
    lastColorMap = cachedColorMap;
}

float LfpLatencySpectrogram::sampleToY(float sample) const
{
    const float h = static_cast<float>(std::max(1, getHeight()));
    const float visible = static_cast<float>(getCachedVisibleSamples());
    const float norm = (sample - static_cast<float>(cachedStartSample)) / visible;
    return h * (1.0f - norm);
}

int LfpLatencySpectrogram::yToSample(float y) const
{
    const float h = static_cast<float>(std::max(1, getHeight()));
    const float visible = static_cast<float>(getCachedVisibleSamples());
    const float norm = 1.0f - (y / h);
    const int sample = static_cast<int>(std::lround(static_cast<float>(cachedStartSample) + norm * visible));
    return std::clamp(sample, 0, DATA_CACHE_SIZE_SAMPLES - 1);
}

float LfpLatencySpectrogram::trackAgeToXCenter(int trackAge) const
{
    const int tracks = std::max(1, cachedTracksToDisplay);
    const int imgW = std::max(1, getImageWidth());
    const int pixelsPerTrack = std::max(1, imgW / tracks);
    const float imgCenter = static_cast<float>(imgW) - (static_cast<float>(trackAge) + 0.5f) * static_cast<float>(pixelsPerTrack);
    return (imgCenter / static_cast<float>(imgW)) * static_cast<float>(getWidth());
}

int LfpLatencySpectrogram::getTracksToDisplay() const
{
    return cachedTracksToDisplay;
}

double LfpLatencySpectrogram::getCachedSampleRate() const
{
    return cachedSampleRate;
}

int LfpLatencySpectrogram::getCachedStartSample() const
{
    return cachedStartSample;
}

int LfpLatencySpectrogram::getCachedVisibleSamples() const
{
    return std::max(1, getImageHeight() * cachedSpw);
}

uint32_t LfpLatencySpectrogram::getCachedCurrentTrack() const
{
    return cachedCurrentTrack;
}

bool LfpLatencySpectrogram::computeAutoContrast(LfpLatencyProcessor &processor, float &outLow, float &outHigh) const
{
    const int start = std::clamp(cachedStartSample, 0, DATA_CACHE_SIZE_SAMPLES - 1);
    const int end = std::min(DATA_CACHE_SIZE_SAMPLES, start + getCachedVisibleSamples());
    if (start >= end)
    {
        return false;
    }

    const double sr = (cachedSampleRate > 0.0) ? cachedSampleRate : 30000.0;
    const int blankSamples = std::clamp(
        static_cast<int>(std::llround((static_cast<double>(processor.getArtifactBlankingMs()) * sr) / 1000.0)),
        0,
        DATA_CACHE_SIZE_SAMPLES - 1);
    const int effectiveStart = (std::max(start, blankSamples) < end) ? std::max(start, blankSamples) : start;

    const int tracks = std::max(1, cachedTracksToDisplay);
    std::vector<float> samples;
    samples.reserve(static_cast<size_t>(tracks) * static_cast<size_t>(end - effectiveStart));

    for (int t = 0; t < tracks; ++t)
    {
        const float *row = processor.getdataCacheRow(t);
        if (row == nullptr)
        {
            continue;
        }
        for (int s = effectiveStart; s < end; ++s)
        {
            const float val = row[s];
            if (std::isfinite(val) && val >= 0.0f)
            {
                samples.push_back(val);
            }
        }
    }

    if (samples.empty())
    {
        return false;
    }

    const size_t n = samples.size();
    const size_t lowIdx = std::min(n - 1, static_cast<size_t>(0.50 * static_cast<double>(n - 1)));
    const size_t highIdx = std::min(n - 1, static_cast<size_t>(0.995 * static_cast<double>(n - 1)));

    std::nth_element(samples.begin(), samples.begin() + static_cast<std::ptrdiff_t>(lowIdx), samples.end());
    outLow = samples[lowIdx];

    std::nth_element(samples.begin() + static_cast<std::ptrdiff_t>(lowIdx),
                     samples.begin() + static_cast<std::ptrdiff_t>(highIdx),
                     samples.end());
    outHigh = samples[highIdx];

    if (outHigh < outLow + 1.0f)
    {
        outHigh = outLow + 1.0f;
    }

    return true;
}

bool LfpLatencySpectrogram::getActiveBracketSampleRange(int &outCenterSample, int &outHalfWidth) const
{
    for (const auto &group : cachedOverlays)
    {
        if (group.isActive)
        {
            outCenterSample = group.templateSpike.spikeSampleLatency;
            outHalfWidth = std::max(1, group.templateSpike.windowSize);
            return true;
        }
    }

    outCenterSample = cachedSearchLatency;
    outHalfWidth = std::max(1, cachedSearchHalfWidth);
    return false;
}

void LfpLatencySpectrogram::drawBracket(Graphics &g,
                                        int centerSample,
                                        int halfWidth,
                                        juce::Colour colour,
                                        bool isActive,
                                        bool isTracking) const
{
    const float w = static_cast<float>(getWidth());
    const float h = static_cast<float>(getHeight());
    if (w <= 0.0f || h <= 0.0f)
    {
        return;
    }

    const float bracketW = std::min(36.0f, std::max(16.0f, w / static_cast<float>(std::max(1, cachedTracksToDisplay))));
    const float bracketLeft = w - bracketW;
    const float bracketRight = w - 1.0f;

    const int hw = std::max(1, halfWidth);
    const float yTopRaw = sampleToY(static_cast<float>(centerSample + hw));
    const float yBottomRaw = sampleToY(static_cast<float>(centerSample - hw));
    const float yCenterRaw = sampleToY(static_cast<float>(centerSample));

    const float yTop = std::clamp(std::min(yTopRaw, yBottomRaw), 0.0f, h);
    const float yBottom = std::clamp(std::max(yTopRaw, yBottomRaw), 0.0f, h);

    g.setColour(colour.withAlpha(isActive ? 0.22f : 0.12f));
    g.fillRect(juce::Rectangle<float>(bracketLeft, yTop, bracketRight - bracketLeft, std::max(1.0f, yBottom - yTop)));

    const float strokeW = isActive ? 2.0f : 1.2f;
    g.setColour(colour.withAlpha(isActive ? 0.95f : 0.75f));
    g.drawLine(bracketLeft, yTop, bracketRight, yTop, strokeW);
    g.drawLine(bracketLeft, yBottom, bracketRight, yBottom, strokeW);
    g.drawLine(bracketRight, yTop, bracketRight, yBottom, strokeW);

    if (yCenterRaw >= 0.0f && yCenterRaw <= h)
    {
        g.drawLine(bracketRight - 6.0f, yCenterRaw, bracketRight, yCenterRaw, 1.2f);
    }

    if (isTracking)
    {
        const float badgeY = std::clamp(yCenterRaw - 8.0f, 2.0f, std::max(2.0f, h - 18.0f));
        const juce::Rectangle<float> badgeRect(std::max(2.0f, bracketLeft - 18.0f), badgeY, 15.0f, 16.0f);
        g.setColour(juce::Colour(0xcc14161a));
        g.fillRoundedRectangle(badgeRect, 3.0f);
        g.setColour(colour);
        g.drawRoundedRectangle(badgeRect, 3.0f, 1.0f);
        g.setFont(juce::Font(juce::FontOptions(10.0f, juce::Font::bold)));
        g.drawText("V", badgeRect, juce::Justification::centred, false);
    }

    if (isActive)
    {
        const float handleCenterX = 0.5f * (bracketLeft + bracketRight);
        g.setColour(colour);
        g.fillRoundedRectangle(handleCenterX - 5.0f, std::clamp(yTop - 2.0f, 0.0f, std::max(0.0f, h - 4.0f)), 10.0f, 4.0f, 2.0f);
        g.fillRoundedRectangle(handleCenterX - 5.0f, std::clamp(yBottom - 2.0f, 0.0f, std::max(0.0f, h - 4.0f)), 10.0f, 4.0f, 2.0f);
    }
}

void LfpLatencySpectrogram::paint(Graphics &g)
{
    const auto bounds = getLocalBounds();
    if (bounds.isEmpty())
    {
        return;
    }

    g.drawImage(image, bounds.toFloat(), RectanglePlacement::stretchToFit);

    const float w = static_cast<float>(bounds.getWidth());
    const float h = static_cast<float>(bounds.getHeight());
    const double sr = (cachedSampleRate > 0.0) ? cachedSampleRate : 30000.0;

    // Horizontal ms grid lines
    const double startMs = (static_cast<double>(cachedStartSample) * 1000.0) / sr;
    const double visibleSpanMs = (static_cast<double>(getCachedVisibleSamples()) * 1000.0) / sr;
    const double endMs = startMs + visibleSpanMs;
    const double stepMs = chooseNiceTickStepMs(visibleSpanMs, bounds.getHeight());
    if (stepMs > 0.0)
    {
        g.setColour(juce::Colours::white.withAlpha(0.08f));
        const double firstTickMs = std::ceil(startMs / stepMs) * stepMs;
        for (double tickMs = firstTickMs; tickMs <= endMs + 1e-6; tickMs += stepMs)
        {
            const float samplePos = static_cast<float>((tickMs * sr) / 1000.0);
            const float y = sampleToY(samplePos);
            if (y >= 0.0f && y <= h)
            {
                g.drawHorizontalLine(static_cast<int>(std::lround(y)), 0.0f, w);
            }
        }
    }

    if (cachedArtifactBlankingMs > 0.0f)
    {
        const float blankEndSample = static_cast<float>((static_cast<double>(cachedArtifactBlankingMs) * sr) / 1000.0);
        if (blankEndSample > static_cast<float>(cachedStartSample))
        {
            const float yBottomEdge = std::clamp(sampleToY(static_cast<float>(cachedStartSample)), 0.0f, h);
            const float yBlankTop = std::clamp(sampleToY(blankEndSample), 0.0f, h);
            if (yBottomEdge > yBlankTop + 1.0f)
            {
                g.setColour(juce::Colour(0x3320242c));
                g.fillRect(juce::Rectangle<float>(0.0f, yBlankTop, w, yBottomEdge - yBlankTop));

                float dash[] = {4.0f, 3.0f};
                g.setColour(juce::Colour(0x99ffb74d));
                g.drawDashedLine(juce::Line<float>(0.0f, yBlankTop, w, yBlankTop), dash, 2, 1.0f);

                if (yBottomEdge - yBlankTop >= 14.0f)
                {
                    g.setColour(juce::Colour(0xccffb74d));
                    g.setFont(juce::Font(juce::FontOptions(10.0f)));
                    g.drawText("Blank " + juce::String(cachedArtifactBlankingMs, 1) + " ms",
                               juce::Rectangle<float>(6.0f, yBlankTop + 1.0f, 110.0f, 12.0f),
                               juce::Justification::centredLeft,
                               false);
                }
            }
        }
    }

    bool anyActiveGroup = false;
    for (const auto &group : cachedOverlays)
    {
        const juce::Colour groupColour = getSpikeGroupColour(group.groupIndex);

        if (group.isActive)
        {
            anyActiveGroup = true;
        }

        drawBracket(g,
                    group.templateSpike.spikeSampleLatency,
                    group.templateSpike.windowSize,
                    groupColour,
                    group.isActive,
                    group.isTracking);
    }

    if (!anyActiveGroup)
    {
        drawBracket(g,
                    cachedSearchLatency,
                    cachedSearchHalfWidth,
                    juce::Colour(0xfffff176),
                    true,
                    false);
    }

    if (mouseInside)
    {
        const float hx = std::clamp(hoverPos.x, 0.0f, w);
        const float hy = std::clamp(hoverPos.y, 0.0f, h);

        g.setColour(juce::Colours::white.withAlpha(0.25f));
        g.drawHorizontalLine(static_cast<int>(std::lround(hy)), 0.0f, w);
        g.drawVerticalLine(static_cast<int>(std::lround(hx)), 0.0f, h);

        const int imgW = std::max(1, getImageWidth());
        const int imgH = std::max(1, getImageHeight());
        const int pixelsPerTrack = std::max(1, imgW / std::max(1, cachedTracksToDisplay));
        const float imgX = (hx / std::max(1.0f, w)) * static_cast<float>(imgW);
        int trackAge = static_cast<int>(std::floor((static_cast<float>(imgW) - imgX) / static_cast<float>(pixelsPerTrack)));
        trackAge = std::clamp(trackAge, 0, std::max(0, cachedTracksToDisplay - 1));

        const float normFromBottom = 1.0f - (hy / std::max(1.0f, h));
        int lineIdx = static_cast<int>(std::floor(normFromBottom * static_cast<float>(imgH)));
        lineIdx = std::clamp(lineIdx, 0, imgH - 1);

        float peakUv = 0.0f;
        const size_t tIdx = static_cast<size_t>(trackAge);
        const size_t lIdx = static_cast<size_t>(lineIdx);
        if (tIdx < peakMap.size() && lIdx < peakMap[tIdx].size())
        {
            peakUv = peakMap[tIdx][lIdx];
        }

        const int hoverSample = yToSample(hy);
        const double hoverMs = (static_cast<double>(hoverSample) * 1000.0) / sr;
        const juce::String hudText = juce::String(hoverMs, 1) + " ms | Sweep -" +
                                     juce::String(trackAge) + " | Peak " +
                                     juce::String(peakUv, 1) + " uV";

        const juce::Font hudFont{juce::FontOptions(11.0f)};
        juce::GlyphArrangement ga;
        ga.addLineOfText(hudFont, hudText, 0.0f, 0.0f);
        const float textWidth = ga.getBoundingBox(0, -1, true).getWidth();
        const float pillWidth = std::min(w - 16.0f, textWidth + 16.0f);
        const juce::Rectangle<float> hudRect(8.0f, 8.0f, std::max(40.0f, pillWidth), 20.0f);

        g.setColour(juce::Colour(0xcc14161a));
        g.fillRoundedRectangle(hudRect, 4.0f);
        g.setColour(juce::Colour(0xff4a4f59));
        g.drawRoundedRectangle(hudRect, 4.0f, 1.0f);
        g.setColour(juce::Colours::white);
        g.setFont(hudFont);
        g.drawText(hudText, hudRect.reduced(6.0f, 0.0f), juce::Justification::centredLeft, true);
    }
}

void LfpLatencySpectrogram::mouseMove(const MouseEvent &e)
{
    mouseInside = true;
    hoverPos = e.position;

    bool overResizeHandle = false;
    if (e.position.x >= static_cast<float>(getWidth()) - kRightEdgeHitZonePx)
    {
        int centerSample = 0;
        int halfWidth = 1;
        getActiveBracketSampleRange(centerSample, halfWidth);

        const float h = static_cast<float>(getHeight());
        const float yTopRaw = sampleToY(static_cast<float>(centerSample + halfWidth));
        const float yBottomRaw = sampleToY(static_cast<float>(centerSample - halfWidth));
        const float yTop = std::clamp(std::min(yTopRaw, yBottomRaw), 0.0f, h);
        const float yBottom = std::clamp(std::max(yTopRaw, yBottomRaw), 0.0f, h);

        if (std::abs(e.position.y - yTop) <= kBracketHandleHitTolerancePx ||
            std::abs(e.position.y - yBottom) <= kBracketHandleHitTolerancePx)
        {
            overResizeHandle = true;
        }
    }

    setMouseCursor(overResizeHandle ? juce::MouseCursor::UpDownResizeCursor
                                    : juce::MouseCursor::CrosshairCursor);
    repaint();
}

void LfpLatencySpectrogram::mouseExit(const MouseEvent &)
{
    mouseInside = false;
    setMouseCursor(juce::MouseCursor::NormalCursor);
    repaint();
}

void LfpLatencySpectrogram::mouseDown(const MouseEvent &e)
{
    if (auto *p = getParentComponent())
    {
        p->grabKeyboardFocus();
    }

    mouseInside = true;
    hoverPos = e.position;

    if (e.mods.isShiftDown() || e.mods.isMiddleButtonDown() || e.mods.isRightButtonDown())
    {
        dragMode = DragMode::PanViewport;
        dragStartY = e.position.y;
        dragStartSample = cachedStartSample;
        setMouseCursor(juce::MouseCursor::DraggingHandCursor);
        return;
    }

    if (e.mods.isCtrlDown() || e.mods.isCommandDown())
    {
        dragMode = DragMode::None;
        if (onAddSpikeAtSample)
        {
            onAddSpikeAtSample(yToSample(e.position.y));
        }
        repaint();
        return;
    }

    const float w = static_cast<float>(getWidth());
    const float h = static_cast<float>(getHeight());
    if (e.position.x >= w - kRightEdgeHitZonePx)
    {
        int centerSample = 0;
        int halfWidth = 1;
        getActiveBracketSampleRange(centerSample, halfWidth);

        const float yTopRaw = sampleToY(static_cast<float>(centerSample + halfWidth));
        const float yBottomRaw = sampleToY(static_cast<float>(centerSample - halfWidth));
        const float yTop = std::clamp(std::min(yTopRaw, yBottomRaw), 0.0f, h);
        const float yBottom = std::clamp(std::max(yTopRaw, yBottomRaw), 0.0f, h);

        const float distTop = std::abs(e.position.y - yTop);
        const float distBottom = std::abs(e.position.y - yBottom);
        if (distTop <= kBracketHandleHitTolerancePx && distTop <= distBottom)
        {
            dragMode = DragMode::ResizeTop;
            dragCenterSample = centerSample;
            return;
        }
        if (distBottom <= kBracketHandleHitTolerancePx)
        {
            dragMode = DragMode::ResizeBottom;
            dragCenterSample = centerSample;
            return;
        }

        const float bracketW = std::min(36.0f, std::max(16.0f, w / static_cast<float>(std::max(1, cachedTracksToDisplay))));
        if (e.position.x >= w - std::max(kRightEdgeHitZonePx, bracketW))
        {
            for (const auto &group : cachedOverlays)
            {
                if (group.isActive)
                {
                    continue;
                }
                const int hw = std::max(1, group.templateSpike.windowSize);
                const float gyTopRaw = sampleToY(static_cast<float>(group.templateSpike.spikeSampleLatency + hw));
                const float gyBottomRaw = sampleToY(static_cast<float>(group.templateSpike.spikeSampleLatency - hw));
                const float gyTop = std::clamp(std::min(gyTopRaw, gyBottomRaw), 0.0f, h);
                const float gyBottom = std::clamp(std::max(gyTopRaw, gyBottomRaw), 0.0f, h);

                if (e.position.y >= gyTop - 3.0f && e.position.y <= gyBottom + 3.0f)
                {
                    dragMode = DragMode::None;
                    if (onSelectSpikeGroup)
                    {
                        onSelectSpikeGroup(group.groupIndex);
                    }
                    repaint();
                    return;
                }
            }
        }
    }

    dragMode = DragMode::MoveSearchBox;
    const int sample = yToSample(e.position.y);
    cachedSearchLatency = sample;
    if (onSearchLatencyChanged)
    {
        onSearchLatencyChanged(sample);
    }
    repaint();
}

void LfpLatencySpectrogram::mouseDrag(const MouseEvent &e)
{
    mouseInside = true;
    hoverPos = e.position;

    switch (dragMode)
    {
    case DragMode::PanViewport:
    {
        const float h = static_cast<float>(std::max(1, getHeight()));
        const int visible = getCachedVisibleSamples();
        const float deltaY = e.position.y - dragStartY;
        const int deltaSamples = static_cast<int>(std::lround((deltaY / h) * static_cast<float>(visible)));
        const int maxStart = std::max(0, DATA_CACHE_SIZE_SAMPLES - std::min(DATA_CACHE_SIZE_SAMPLES, visible));
        const int newStart = std::clamp(dragStartSample + deltaSamples, 0, maxStart);
        cachedStartSample = newStart;
        if (onViewportChanged)
        {
            onViewportChanged(newStart, cachedSpw);
        }
        break;
    }

    case DragMode::ResizeTop:
    {
        const int sampleAtCursor = yToSample(e.position.y);
        const int newHalfWidth = std::clamp(sampleAtCursor - dragCenterSample, 1, 1000);
        cachedSearchHalfWidth = newHalfWidth;
        if (onSearchWidthChanged)
        {
            onSearchWidthChanged(newHalfWidth);
        }
        break;
    }

    case DragMode::ResizeBottom:
    {
        const int sampleAtCursor = yToSample(e.position.y);
        const int newHalfWidth = std::clamp(dragCenterSample - sampleAtCursor, 1, 1000);
        cachedSearchHalfWidth = newHalfWidth;
        if (onSearchWidthChanged)
        {
            onSearchWidthChanged(newHalfWidth);
        }
        break;
    }

    case DragMode::MoveSearchBox:
    {
        const int sample = yToSample(e.position.y);
        cachedSearchLatency = sample;
        if (onSearchLatencyChanged)
        {
            onSearchLatencyChanged(sample);
        }
        break;
    }

    case DragMode::None:
        return;
    }

    repaint();
}

void LfpLatencySpectrogram::mouseUp(const MouseEvent &)
{
    if (dragMode != DragMode::None)
    {
        dragMode = DragMode::None;
        setMouseCursor(juce::MouseCursor::CrosshairCursor);
        if (onInteractionFinished)
        {
            onInteractionFinished();
        }
    }
}

void LfpLatencySpectrogram::mouseWheelMove(const MouseEvent &e, const MouseWheelDetails &wheel)
{
    const float delta = (std::abs(wheel.deltaY) > 1e-6f) ? wheel.deltaY : wheel.deltaX;
    if (std::abs(delta) < 1e-6f)
    {
        return;
    }

    const int imgH = std::max(1, getImageHeight());
    const float h = static_cast<float>(std::max(1, getHeight()));

    if (e.mods.isCommandDown() || e.mods.isCtrlDown())
    {
        const int maxSpw = std::max(1, DATA_CACHE_SIZE_SAMPLES / imgH);
        const float normFromBottom = std::clamp(1.0f - (e.position.y / h), 0.0f, 1.0f);
        const float oldVisible = static_cast<float>(imgH * cachedSpw);
        const float anchorSample = static_cast<float>(cachedStartSample) + normFromBottom * oldVisible;

        const double scale = (delta > 0.0f) ? 0.85 : (1.0 / 0.85);
        int newSpw = static_cast<int>(std::lround(static_cast<double>(cachedSpw) * scale));
        if (newSpw == cachedSpw)
        {
            newSpw += (delta > 0.0f) ? -1 : 1;
        }
        newSpw = std::clamp(newSpw, 1, maxSpw);

        const int newVisible = imgH * newSpw;
        int newStart = static_cast<int>(std::lround(anchorSample - normFromBottom * static_cast<float>(newVisible)));
        const int maxStart = std::max(0, DATA_CACHE_SIZE_SAMPLES - std::min(DATA_CACHE_SIZE_SAMPLES, newVisible));
        newStart = std::clamp(newStart, 0, maxStart);

        cachedSpw = newSpw;
        cachedStartSample = newStart;
        if (onViewportChanged)
        {
            onViewportChanged(newStart, newSpw);
        }
        if (onInteractionFinished)
        {
            onInteractionFinished();
        }
        repaint();
        return;
    }

    const int visible = getCachedVisibleSamples();
    const int step = std::max(1, static_cast<int>(std::lround(static_cast<double>(visible) * 0.10)));
    const int dir = (delta > 0.0f) ? 1 : -1;
    const int maxStart = std::max(0, DATA_CACHE_SIZE_SAMPLES - std::min(DATA_CACHE_SIZE_SAMPLES, visible));
    const int newStart = std::clamp(cachedStartSample + dir * step, 0, maxStart);

    cachedStartSample = newStart;
    if (onViewportChanged)
    {
        onViewportChanged(newStart, cachedSpw);
    }
    if (onInteractionFinished)
    {
        onInteractionFinished();
    }
    repaint();
}