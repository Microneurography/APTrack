// LfpLatencySpectrogramPanel.h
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

#ifndef LFPLATENCYSPECTROGRAMPANEL_H
#define LFPLATENCYSPECTROGRAMPANEL_H

#include <EditorHeaders.h>
#include "APTrackColours.h"
#include "LfpLatencyProcessor.h"
#include "LfpLatencySpectrogram.h"
#include <cstdint>
#include <functional>
#include <memory>
#include <vector>

class LfpLatencyProcessorVisualizerContentComponent;

class LfpLatencySpectrogramPanel : public Component
{
public:
    LfpLatencySpectrogramPanel(LfpLatencyProcessorVisualizerContentComponent *contentPtr);
    void resized() override;
    void paint(Graphics &g) override;
    void mouseMove(const MouseEvent &e) override;
    void mouseExit(const MouseEvent &e) override;
    void mouseDown(const MouseEvent &e) override;
    void mouseDrag(const MouseEvent &e) override;
    void mouseUp(const MouseEvent &e) override;

    LfpLatencySpectrogram *getSpectrogram() const;
    void updateSpectrogram(LfpLatencyProcessor &processor, const LfpLatencyProcessorVisualizerContentComponent &visualizerContent);
    void notifyTriggerReceived(uint32_t sweepNumber);
    void setSpikeStatus(bool hasActiveOrTracked, bool hasTrial, bool lastHit);
    void setSelectedColorMapId(int id, juce::NotificationType notification = juce::dontSendNotification);

    void setSearchBoxValue(double newValue, juce::NotificationType notification = juce::dontSendNotification);
    double getSearchBoxValue() const;
    void changeSearchBoxValue(double deltaValue);
    void setSearchBoxWidthValue(double newValue, juce::NotificationType notification = juce::dontSendNotification);
    void spikeIndicatorTrue(bool spikeFound);
    int getImageHeight() const;
    int getImageWidth() const;

    std::function<void(int colorMapId)> onColorMapChanged;
    std::function<void()> onAutoContrastClicked;
    std::function<void()> onResetViewClicked;
    std::function<void(float detectionThresholdUv)> onDetectionThresholdChanged;
    std::function<void()> onThresholdInteractionFinished;
    std::function<void()> onAuxChannelsClicked;

    juce::Rectangle<int> getAuxButtonBoundsInParent() const;

private:
    static constexpr int kMaxColorbarHitMarks = 20;

    juce::Rectangle<int> getColorbarBounds() const;
    bool isPointOverColorbar(juce::Point<float> pos) const;
    void updateDetectionThresholdFromY(float y);
    int getAuxBarHeight() const;
    juce::Rectangle<int> getAuxRowGridBounds(int rowIndex) const;
    juce::Rectangle<int> getAuxRowLabelBounds(int rowIndex) const;
    void updateAuxButtonAppearance();
    bool hitTestAuxGrid(juce::Point<float> pos, int &outRow, int &outTrackAge) const;
    bool hitTestAuxLabel(juce::Point<float> pos, int &outRow) const;

    std::unique_ptr<LfpLatencySpectrogram> spectrogram;
    std::unique_ptr<TextButton> auxChannelsButton;
    std::unique_ptr<ComboBox> colorMapComboBox;
    std::unique_ptr<TextButton> autoContrastButton;
    std::unique_ptr<TextButton> resetViewButton;

    const LfpLatencyProcessorVisualizerContentComponent &content;

    uint32_t currentSweepNumber = 0;
    double lastTriggerMs = -10000.0;
    bool hasActiveOrTrackedSpike = false;
    bool hasSpikeTrial = false;
    bool lastSpikeHit = false;
    bool hoveringColorbar = false;
    bool draggingDetectionThreshold = false;

    bool showAuxBar = true;
    int totalAuxChannelCount = 0;
    std::vector<AuxChannelRowSnapshot> auxRows;
    int hoveredAuxRow = -1;
    int hoveredAuxTrackAge = -1;
    bool hoveringAuxLabel = false;

    int selectedUnitGroupIndex = -1;
    std::vector<float> selectedUnitRecentHitPeaks;

    double cachedSearchBoxValue = 150.0;
    double cachedSearchBoxWidth = 30.0;
};

#endif
