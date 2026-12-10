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

#include "LfpLatencyProcessorVisualizer.h"
#include "LfpLatencyProcessor.h"
#include <algorithm>
#include <cmath>
#include <iomanip>
#include <sstream>

LfpLatencyProcessorVisualizer::LfpLatencyProcessorVisualizer(LfpLatencyProcessor *processor_pointer)
    : Visualizer(processor_pointer), content(processor_pointer)
{
    addAndMakeVisible(&content);

    // Set Visualizer refresh rate (20 Hz)
    refreshRate = 20;

    startCallbacks();

    // Store pointer to processor
    processor = processor_pointer;
}

LfpLatencyProcessorVisualizer::~LfpLatencyProcessorVisualizer()
{
    processor = nullptr;
    stopCallbacks();
}

void LfpLatencyProcessorVisualizer::resized()
{
    content.setBounds(getLocalBounds());
}

void LfpLatencyProcessorVisualizer::refreshState()
{
}

void LfpLatencyProcessorVisualizer::updateSettings()
{
    if (processor == nullptr)
    {
        return;
    }

    int numAvailiableChannels = processor->getTotalContinuousChannels();

    int last_triggerChannelId = content.triggerChannelComboBox->getSelectedId();
    int last_dataChannelID = content.dataChannelComboBox->getSelectedId();

    content.triggerChannelComboBox->clear(juce::dontSendNotification);
    content.dataChannelComboBox->clear(juce::dontSendNotification);

    content.triggerChannelComboBox->addSectionHeading("Trigger");
    content.dataChannelComboBox->addSectionHeading("Data");

    for (int ii = 0; ii < numAvailiableChannels; ii++)
    {
        auto datastream = processor->getContinuousChannel(ii);
        content.triggerChannelComboBox->addItem(datastream->getName(), ii + 1);
        content.dataChannelComboBox->addItem(datastream->getName(), ii + 1);
    }

    if (last_triggerChannelId > 0 && last_triggerChannelId <= numAvailiableChannels)
    {
        content.triggerChannelComboBox->setSelectedId(last_triggerChannelId, juce::dontSendNotification);
    }
    else
    {
        content.triggerChannelComboBox->setSelectedId(0, juce::dontSendNotification);
        processor->resetTriggerChannel();
    }

    if (last_dataChannelID > 0 && last_dataChannelID <= numAvailiableChannels)
    {
        content.dataChannelComboBox->setSelectedId(last_dataChannelID, juce::dontSendNotification);
    }
    else
    {
        content.dataChannelComboBox->setSelectedId(0, juce::dontSendNotification);
        processor->resetDataChannel();
    }
}

void LfpLatencyProcessorVisualizer::refresh()
{
    repaint();
}

void LfpLatencyProcessorVisualizer::beginAnimation()
{
    startCallbacks();
}

void LfpLatencyProcessorVisualizer::endAnimation()
{
    stopCallbacks();
}

void LfpLatencyProcessorVisualizer::timerCallback()
{
    if (processor == nullptr)
    {
        return;
    }

    processor->changeParameter(1, static_cast<float>(content.subsamplesPerWindow));
    processor->changeParameter(2, static_cast<float>(content.startingSample));

    const int trigSelectedId = content.triggerChannelComboBox->getSelectedId();
    if (trigSelectedId > 0)
    {
        processor->changeParameter(3, static_cast<float>(trigSelectedId - 1));
    }

    const int dataSelectedId = content.dataChannelComboBox->getSelectedId();
    if (dataSelectedId > 0)
    {
        processor->changeParameter(4, static_cast<float>(dataSelectedId - 1));
    }

    processor->changeParameter(5, static_cast<float>(content.rightMiddlePanel->getTriggerThresholdValue()));

    if (processor->pulsePalController)
    {
        const float sv = processor->pulsePalController->getStimulusVoltage();
        const float maxSv = processor->pulsePalController->getMaxStimulusVoltage();
        const float minSv = processor->pulsePalController->getMinStimulusVoltage();

        content.stimulusVoltageSlider->setValue(sv, juce::NotificationType::dontSendNotification);
        content.stimulusVoltageSlider->setMaxValue(maxSv, juce::NotificationType::dontSendNotification);
        content.stimulusVoltageSlider->setMinValue(minSv, juce::NotificationType::dontSendNotification);

        const String svText = String(sv, 2) + " V";
        if (content.stimulusVoltage_text->getText() != svText)
            content.stimulusVoltage_text->setText(svText, juce::dontSendNotification);

        const String maxText = String(maxSv, 2) + " V";
        if (content.stimulusVoltageMax_text->getText() != maxText)
            content.stimulusVoltageMax_text->setText(maxText, juce::dontSendNotification);

        const String minText = String(minSv, 2) + " V";
        if (content.stimulusVoltageMin_text->getText() != minText)
            content.stimulusVoltageMin_text->setText(minText, juce::dontSendNotification);
    }

    content.trackSpike_DecreaseRate_Slider->setValue(processor->getTrackingDecreaseRate(), juce::NotificationType::dontSendNotification);
    content.trackSpike_IncreaseRate_Slider->setValue(processor->getTrackingIncreaseRate(), juce::NotificationType::dontSendNotification);

    const double activeSr = processor->getActiveDataSampleRate();
    const float sampleRate = (std::isfinite(activeSr) && activeSr > 0.0)
                                 ? static_cast<float>(activeSr)
                                 : 30000.0f;
    content.setSampleRate(static_cast<double>(sampleRate));

    const int selectedIdx = processor->getSelectedSpike();
    if (selectedIdx >= 0)
    {
        SpikeGroupSnapshot snapshot;
        if (processor->getSpikeGroupSnapshot(selectedIdx, snapshot))
        {
            content.setSearchBoxSampleLocation(snapshot.templateSpike.spikeSampleLatency);
            content.searchBoxWidth = std::clamp(snapshot.templateSpike.windowSize, 1, 1000);
            content.spectrogramControlPanel->setSearchBoxWidthValue(snapshot.templateSpike.windowSize, juce::dontSendNotification);
            content.detectionThreshold = snapshot.templateSpike.threshold;
            content.spectrogramControlPanel->setDetectionThresholdValue(snapshot.templateSpike.threshold, juce::dontSendNotification);
        }
    }

    // Update spectrogram image
    updateSpectrogram();
    content.spikeTracker->updateContent();

    std::ostringstream ss_ms_latency;
    ss_ms_latency << std::fixed << std::setprecision(2) << (content.getSearchBoxSampleLocation() * 1000.0f) / sampleRate;
    content.rightMiddlePanel->setROISpikeLatencyText(ss_ms_latency.str());

    const float roiPeak = processor->getPeakInWindow(0, content.getSearchBoxSampleLocation(), content.getSearchBoxWidth());
    content.rightMiddlePanel->setROISpikeMagnitudeText(roiPeak >= 0.0f ? String(roiPeak, 1).toStdString() : "--");

    if (processor->checkEventReceived())
    {
        processor->resetEventFlag();
        content.spectrogramPanel->notifyTriggerReceived(processor->getCurrentTrack());
        content.spikeTracker->visibilityChanged();
    }

    int targetIdx = selectedIdx;
    if (targetIdx < 0)
    {
        targetIdx = processor->getTrackingSpike();
    }

    bool hasTarget = false;
    bool hasTrial = false;
    bool lastHit = false;
    if (targetIdx >= 0)
    {
        const auto overlays = processor->getSpikeGroupOverlays(1);
        for (const auto &ov : overlays)
        {
            if (ov.groupIndex == targetIdx)
            {
                hasTarget = true;
                hasTrial = ov.hasLastTrial;
                lastHit = ov.lastTrialHit;
                break;
            }
        }
    }
    content.spectrogramPanel->setSpikeStatus(hasTarget, hasTrial, lastHit);

    refresh();
}

void LfpLatencyProcessorVisualizer::updateSpectrogram()
{
    content.spectrogramPanel->updateSpectrogram(*processor, content);
}

void LfpLatencyProcessorVisualizer::loadCustomParametersFromXml(XmlElement *xml) {}