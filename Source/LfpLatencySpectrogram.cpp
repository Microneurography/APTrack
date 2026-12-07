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
#include <algorithm>

LfpLatencySpectrogram::LfpLatencySpectrogram(int imageWidth, int imageHeight)
    : image(Image::RGB, imageWidth, imageHeight, true),
      bmap(tracksAmount, std::vector<float>(static_cast<size_t>(std::max(1, imageHeight)), 0.0f))
{
    paintAll(Colours::yellowgreen);
}

void LfpLatencySpectrogram::paint(Graphics &g)
{
    auto area = getLocalBounds();
    g.drawImageWithin(image,
                      area.getX(), area.getY(),
                      area.getWidth(), area.getHeight(),
                      RectanglePlacement(RectanglePlacement::stretchToFit));
}

int LfpLatencySpectrogram::getImageHeight() const
{
    return image.getHeight();
}

int LfpLatencySpectrogram::getImageWidth() const
{
    return image.getWidth();
}

void LfpLatencySpectrogram::paintAll(Colour colour)
{
    juce::Image::BitmapData bitmapData(image, juce::Image::BitmapData::writeOnly);
    for (int ii = 0; ii < getImageWidth(); ii++)
    {
        for (int jj = 0; jj < getImageHeight(); jj++)
        {
            bitmapData.setPixelColour(ii, jj, colour);
        }
    }
}

const Image &LfpLatencySpectrogram::getImage() const
{
    return image;
}

void LfpLatencySpectrogram::update(LfpLatencyProcessor &processor, const LfpLatencyProcessorVisualizerContentComponent &content)
{
    const int comboBoxSelectedId = content.getColorStyleComboBoxSelectedId();
    int tracksAmount2 = tracksAmount;
    if (comboBoxSelectedId == 5)
    {
        tracksAmount2 = std::max(tracksAmount2 / 2, 1);
    }

    const int draw_imageHeight = getImageHeight();
    const int draw_imageWidth = getImageWidth();
    const int pixelsPerTrack = std::max(1, draw_imageWidth / tracksAmount2);
    const int spw = std::max(1, content.getSubsamplesPerWindow());
    const int startSample = std::clamp(content.getStartingSample(), 0, DATA_CACHE_SIZE_SAMPLES - 1);
    const float lowThresh = content.getLowImageThreshold();
    const float highThresh = std::max(lowThresh + 1e-4f, content.getHighImageThreshold());

    {
        juce::Image::BitmapData bitmapData(image, juce::Image::BitmapData::writeOnly);

        for (int track = 0; track < tracksAmount2; track++)
        {
            const int draw_rightHandEdge = draw_imageWidth - track * pixelsPerTrack;
            int imageLinePoint = 0;

            float *dataToPrint = processor.getdataCacheRow(track);
            if (dataToPrint == nullptr)
            {
                continue;
            }

            float lastWindowPeak = 0.0f;
            int windowSampleCount = 0;
            for (int ii = startSample; ii < DATA_CACHE_SIZE_SAMPLES; ii++)
            {
                const float sample = dataToPrint[ii];

                if (sample > lastWindowPeak)
                {
                    lastWindowPeak = sample;
                }

                ++windowSampleCount;

                if (windowSampleCount >= spw)
                {
                    if (imageLinePoint >= draw_imageHeight)
                    {
                        break;
                    }

                    const float wLevel = std::clamp(jmap(lastWindowPeak, lowThresh, highThresh, 0.0f, 1.0f), 0.0f, 1.0f);
                    const float bLevel = 1.0f - wLevel;
                    bmap[track][imageLinePoint] = wLevel;

                    for (int jj = 0; jj < pixelsPerTrack; jj++)
                    {
                        const int x = draw_rightHandEdge - jj - 1;
                        const int y = draw_imageHeight - imageLinePoint - 1;
                        if (x < 0 || x >= draw_imageWidth || y < 0 || y >= draw_imageHeight)
                        {
                            continue;
                        }
                        switch (comboBoxSelectedId)
                        {
                        case 1:
                            drawHot(bitmapData, x, y, lastWindowPeak, content, wLevel);
                            break;
                        case 2:
                            drawHot(bitmapData, x, y, lastWindowPeak, content, bLevel);
                            break;
                        case 3:
                            drawHotGrayScale(bitmapData, x, y, wLevel);
                            break;
                        case 4:
                            drawHotGrayScale(bitmapData, x, y, bLevel);
                            break;
                        default:
                            break;
                        }
                    }

                    imageLinePoint++;
                    lastWindowPeak = 0.0f;
                    windowSampleCount = 0;
                }
            }

            // Clear any remaining unfilled top pixels for this track
            while (imageLinePoint < draw_imageHeight)
            {
                bmap[track][imageLinePoint] = 0.0f;
                const float clearLevel = (comboBoxSelectedId == 2 || comboBoxSelectedId == 4) ? 1.0f : 0.0f;
                for (int jj = 0; jj < pixelsPerTrack; jj++)
                {
                    const int x = draw_rightHandEdge - jj - 1;
                    const int y = draw_imageHeight - imageLinePoint - 1;
                    if (x >= 0 && x < draw_imageWidth && y >= 0 && y < draw_imageHeight && comboBoxSelectedId != 5)
                    {
                        drawHotGrayScale(bitmapData, x, y, clearLevel);
                    }
                }
                imageLinePoint++;
            }
        }
    }

    const float detectionThreshold_scaled = std::clamp(jmap(content.getDetectionThreshold(), lowThresh, highThresh, 0.0f, 1.0f), 0.0f, 1.0f);
    if (comboBoxSelectedId == 5)
    {
        juce::Graphics g(image);
        g.fillAll(juce::Colours::black);
        g.setOpacity(1.0f);

        for (int x = 0; x < tracksAmount2; x++)
        {
            auto xOffset = draw_imageWidth - ((x + 2) * pixelsPerTrack);
            juce::Path path;
            path.startNewSubPath(static_cast<float>(draw_imageWidth - ((x + 2) * pixelsPerTrack)), static_cast<float>(draw_imageHeight));
            for (int y = 0; y < draw_imageHeight; y++)
            {
                auto curX = xOffset + ((1.0f - bmap[x][y]) * pixelsPerTrack);
                auto curY = static_cast<float>(draw_imageHeight - y);
                path.lineTo(curX, curY);

                // highlight where threshold crossings occur
                if (bmap[x][y] > detectionThreshold_scaled)
                {
                    juce::Path p;
                    p.startNewSubPath(static_cast<float>(draw_imageWidth - ((x + 2) * pixelsPerTrack)), curY);
                    p.lineTo(static_cast<float>(draw_imageWidth - ((x + 2 - 1) * pixelsPerTrack)), curY);
                    g.setColour(juce::Colours::red);
                    g.strokePath(p, juce::PathStrokeType(0.5f));
                }
            }
            g.setColour(juce::Colours::white);
            g.strokePath(path, juce::PathStrokeType(0.5f));
        }

        juce::Path refPath;
        auto curX = draw_imageWidth - (2 * pixelsPerTrack) + ((1.0f - detectionThreshold_scaled) * pixelsPerTrack);
        refPath.startNewSubPath(curX, 0.0f);
        refPath.lineTo(curX, static_cast<float>(draw_imageHeight));
        g.setColour(juce::Colours::green);
        g.strokePath(refPath, juce::PathStrokeType(0.5f));
    }
}

void LfpLatencySpectrogram::drawHot(juce::Image::BitmapData &bitmapData, int x, int y, float lastWindowPeak, const LfpLatencyProcessorVisualizerContentComponent &content, float level)
{
    if (lastWindowPeak > content.getDetectionThreshold() && lastWindowPeak < content.getHighImageThreshold())
    {
        bitmapData.setPixelColour(x, y, Colours::yellowgreen);
    }
    else if (lastWindowPeak > content.getHighImageThreshold())
    {
        bitmapData.setPixelColour(x, y, Colours::red);
    }
    else
    {
        bitmapData.setPixelColour(x, y, Colour::fromFloatRGBA(level, level, level, 1.0f));
    }
}

void LfpLatencySpectrogram::drawHotGrayScale(juce::Image::BitmapData &bitmapData, int x, int y, float level)
{
    bitmapData.setPixelColour(x, y, Colour::fromFloatRGBA(level, level, level, 1.0f));
}