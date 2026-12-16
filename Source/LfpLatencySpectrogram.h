// LfpLatencySpectrogram.h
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

#ifndef LFPLATENCYSPECTROGRAM_H
#define LFPLATENCYSPECTROGRAM_H
#define tracksAmount 60

#include <EditorHeaders.h>
#include "APTrackColours.h"
#include "LfpLatencyProcessor.h"
#include <algorithm>
#include <cmath>
#include <cstdint>
#include <functional>
#include <vector>

class LfpLatencyProcessorVisualizerContentComponent;

class LfpLatencySpectrogram : public Component
{
public:
    LfpLatencySpectrogram(int imageWidth = SPECTROGRAM_WIDTH, int imageHeight = SPECTROGRAM_HEIGHT);

    void paint(Graphics &g) override;
    void mouseMove(const MouseEvent &e) override;
    void mouseExit(const MouseEvent &e) override;
    void mouseDown(const MouseEvent &e) override;
    void mouseDrag(const MouseEvent &e) override;
    void mouseUp(const MouseEvent &e) override;
    void mouseWheelMove(const MouseEvent &e, const MouseWheelDetails &wheel) override;

    int getImageHeight() const;
    int getImageWidth() const;
    const Image &getImage() const;

    void update(LfpLatencyProcessor &processor, const LfpLatencyProcessorVisualizerContentComponent &content);

    float sampleToY(float sample) const;
    int yToSample(float y) const;
    float trackAgeToXCenter(int trackAge) const;

    int getTracksToDisplay() const;
    double getCachedSampleRate() const;
    int getCachedStartSample() const;
    int getCachedVisibleSamples() const;
    uint32_t getCachedCurrentTrack() const;

    bool computeAutoContrast(LfpLatencyProcessor &processor, float &outLow, float &outHigh) const;

    std::function<void(int sampleLatency)> onSearchLatencyChanged;
    std::function<void(int halfWindowSamples)> onSearchWidthChanged;
    std::function<void(int sampleLatency)> onAddSpikeAtSample;
    std::function<void(int groupIndex)> onSelectSpikeGroup;
    std::function<void(int newStartSample, int newSpw)> onViewportChanged;
    std::function<void()> onInteractionFinished;

private:
    enum class DragMode
    {
        None,
        MoveSearchBox,
        ResizeTop,
        ResizeBottom,
        PanViewport
    };

    struct TrackUnitHit
    {
        int sampleLatency = 0;
        int windowSize = 1;
        float threshold = 0.0f;
        int groupIndex = 0;
        bool isActive = false;

        bool operator==(const TrackUnitHit &other) const
        {
            return sampleLatency == other.sampleLatency &&
                   windowSize == other.windowSize &&
                   threshold == other.threshold &&
                   groupIndex == other.groupIndex &&
                   isActive == other.isActive;
        }
    };

    Image image;
    std::vector<std::vector<float>> bmap;
    std::vector<std::vector<float>> peakMap;
    std::vector<std::vector<TrackUnitHit>> trackUnitHits;

    int cachedColorMap = kWhot;
    int cachedTracksToDisplay = tracksAmount;
    uint32_t cachedCurrentTrack = 0;
    double cachedSampleRate = 30000.0;
    int cachedStartSample = 0;
    int cachedSpw = 60;
    float cachedLowThresh = 5.0f;
    float cachedHighThresh = 80.0f;
    float cachedDetThresh = 20.0f;
    int cachedSearchLatency = 150;
    int cachedSearchHalfWidth = 30;
    float cachedArtifactBlankingMs = 5.0f;
    std::vector<SpikeGroupOverlay> cachedOverlays;

    bool hasRenderedOnce = false;
    uint32_t lastTrack = 0;
    int lastSample = -1;
    int lastStartSample = -1;
    int lastSpw = -1;
    float lastLowThresh = -1.0f;
    float lastHighThresh = -1.0f;
    float lastDetThresh = -1.0f;
    int lastColorMap = -1;

    bool mouseInside = false;
    juce::Point<float> hoverPos{};
    DragMode dragMode = DragMode::None;
    float dragStartY = 0.0f;
    int dragStartSample = 0;
    int dragCenterSample = 0;

    void paintAll(Colour colour);
    bool findUnitColourForBin(int track, int binStartSample, int binEndSample, float rawPeak, juce::Colour &outColour) const;
    void renderTrack(LfpLatencyProcessor &processor,
                     int track,
                     int drawImageWidth,
                     int drawImageHeight,
                     int pixelsPerTrack,
                     juce::Image::BitmapData *bitmapData);
    void renderLinesOverlay(int drawImageWidth, int drawImageHeight, int pixelsPerTrack);
    void drawBracket(Graphics &g,
                     int centerSample,
                     int halfWidth,
                     juce::Colour colour,
                     bool isActive,
                     bool isTracking) const;
    bool getActiveBracketSampleRange(int &outCenterSample, int &outHalfWidth) const;
};

#endif
