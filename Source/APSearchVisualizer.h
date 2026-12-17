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

#ifndef APSEARCHVISUALIZER_H_INCLUDED
#define APSEARCHVISUALIZER_H_INCLUDED

#include <VisualizerEditorHeaders.h>
#include <cstdint>
#include <memory>
#include "APSearchProcessor.h"

/**
    Minimalist long-duration microneurography search visualizer.

    Displays a 30s / 2min / 5min rolling high-noise envelope with crisp red
    vertical lines for identified spikes, paired with a Y-axis-aligned
    amplitude distribution and a shared draggable detection threshold line.
*/
class APSearchVisualizer : public Visualizer
{
public:
    explicit APSearchVisualizer(APSearchProcessor *processorPtr);
    ~APSearchVisualizer() override;

    void paint(juce::Graphics &g) override;
    void resized() override;

    void refreshState() override;
    void updateSettings() override;
    void refresh() override;
    void beginAnimation() override;
    void endAnimation() override;
    void timerCallback() override;

    void mouseMove(const juce::MouseEvent &e) override;
    void mouseDown(const juce::MouseEvent &e) override;
    void mouseDrag(const juce::MouseEvent &e) override;
    void mouseUp(const juce::MouseEvent &e) override;
    void mouseWheelMove(const juce::MouseEvent &e, const juce::MouseWheelDetails &wheel) override;

private:
    void syncToolbarFromProcessor(bool forceRebuildChannels);
    void updateSpanButtonStyles();
    void updateFilterButtonStyles();

    float uvToY(float uv) const;
    float yToUv(float y) const;
    bool isNearThresholdHandle(juce::Point<float> pos) const;

    APSearchProcessor *processor = nullptr;
    SearchDisplaySnapshot snapshot;
    uint64_t lastSeenRevision = 0;
    int lastChannelCount = -1;

    // Layout rects (computed in resized())
    juce::Rectangle<int> toolbarBounds;
    juce::Rectangle<int> mainCardBounds;
    juce::Rectangle<int> rasterBounds;
    juce::Rectangle<int> tracePlotBounds;
    juce::Rectangle<int> distPlotBounds;
    juce::Rectangle<int> bottomStripBounds;

    bool draggingThreshold = false;
    bool hoveringThreshold = false;

    // Toolbar controls
    std::unique_ptr<juce::TextButton> span30sButton;
    std::unique_ptr<juce::TextButton> span2mButton;
    std::unique_ptr<juce::TextButton> span5mButton;
    std::unique_ptr<juce::ComboBox> channelCombo;
    std::unique_ptr<juce::TextButton> bandpassButton;
    std::unique_ptr<juce::TextButton> notchButton;
    std::unique_ptr<juce::TextButton> autoScaleButton;
    std::unique_ptr<juce::TextButton> clearButton;
    std::unique_ptr<juce::TextButton> logButton;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR(APSearchVisualizer)
};

#endif // APSEARCHVISUALIZER_H_INCLUDED
