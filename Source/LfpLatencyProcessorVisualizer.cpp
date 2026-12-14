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
    lastSeenStateRevision = processor ? processor->getStateRevision() : 0;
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

    const int numAvailiableChannels = processor->getTotalContinuousChannels();

    content.triggerChannelComboBox->clear(juce::dontSendNotification);
    content.dataChannelComboBox->clear(juce::dontSendNotification);

    content.triggerChannelComboBox->addSectionHeading("Trigger");
    content.dataChannelComboBox->addSectionHeading("Data");

    for (int ii = 0; ii < numAvailiableChannels; ii++)
    {
        auto *datastream = processor->getContinuousChannel(ii);
        const String chanName = (datastream != nullptr) ? datastream->getName() : ("Ch " + String(ii + 1));
        content.triggerChannelComboBox->addItem(chanName, ii + 1);
        content.dataChannelComboBox->addItem(chanName, ii + 1);
    }

    if (numAvailiableChannels > 0)
    {
        const int storedTrigIdx = processor->getTriggerChannelIndex();
        const int trigIdx = std::clamp(storedTrigIdx, 0, numAvailiableChannels - 1);
        if (trigIdx != storedTrigIdx)
        {
            processor->setTriggerChannelIndex(trigIdx);
        }
        content.triggerChannelComboBox->setSelectedId(trigIdx + 1, juce::dontSendNotification);

        const int storedDataIdx = processor->getDataChannelIndex();
        const int dataIdx = std::clamp(storedDataIdx, 0, numAvailiableChannels - 1);
        if (dataIdx != storedDataIdx)
        {
            processor->setDataChannelIndex(dataIdx);
        }
        content.dataChannelComboBox->setSelectedId(dataIdx + 1, juce::dontSendNotification);
    }
    else
    {
        content.triggerChannelComboBox->setSelectedId(0, juce::dontSendNotification);
        content.dataChannelComboBox->setSelectedId(0, juce::dontSendNotification);
    }

    content.updateTriggerControlStates();
    content.updateTriggerSummary();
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

    const uint64_t rev = processor->getStateRevision();
    if (rev != lastSeenStateRevision)
    {
        lastSeenStateRevision = rev;
        content.syncFromProcessorState();
    }

    processor->changeParameter(1, static_cast<float>(content.subsamplesPerWindow));
    processor->changeParameter(2, static_cast<float>(content.startingSample));

    if (content.stimulusPanel != nullptr)
    {
        if (processor->pulsePalController)
        {
            const float sv = processor->pulsePalController->getStimulusVoltage();
            const float maxSv = processor->pulsePalController->getMaxStimulusVoltage();
            const float minSv = processor->pulsePalController->getMinStimulusVoltage();
            content.stimulusPanel->setVoltageState(sv, minSv, maxSv, false);
        }

        content.stimulusPanel->setTrackingRates(processor->getTrackingIncreaseRate(),
                                                processor->getTrackingDecreaseRate(),
                                                false);

        bool anyTracking = false;
        const int groupCount = processor->getSpikeGroupCount();
        for (int i = 0; i < groupCount; ++i)
        {
            SpikeGroupSnapshot sgSnap;
            if (processor->getSpikeGroupSnapshot(i, sgSnap) && sgSnap.isTracking)
            {
                anyTracking = true;
                break;
            }
        }
        content.stimulusPanel->setTrackingActive(anyTracking);
    }

    const double activeSr = processor->getActiveDataSampleRate();
    const float sampleRate = (std::isfinite(activeSr) && activeSr > 0.0)
                                 ? static_cast<float>(activeSr)
                                 : 30000.0f;
    content.setSampleRate(static_cast<double>(sampleRate));

    int activeCenterSample = content.getSearchBoxSampleLocation();
    int activeHalfWidth = content.getSearchBoxWidth();
    float activeDetThresh = content.getDetectionThreshold();
    juce::Colour activeColour(0xff4fc3f7);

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

            activeCenterSample = snapshot.templateSpike.spikeSampleLatency;
            activeHalfWidth = snapshot.templateSpike.windowSize;
            activeDetThresh = snapshot.templateSpike.threshold;
            activeColour = getSpikeGroupColour(selectedIdx);
        }
    }

    // Update spectrogram image and ROI waveform inset
    updateSpectrogram();
    if (content.waveformPanel != nullptr)
    {
        content.waveformPanel->updateWaveform(*processor,
                                              selectedIdx,
                                              activeCenterSample,
                                              activeHalfWidth,
                                              activeDetThresh,
                                              activeColour);
    }
    content.spikeTracker->updateContent();

    if (content.multiChannelGridPanel != nullptr && content.multiChannelGridPanel->isVisible())
    {
        const auto mcSnap = processor->getMultiChannelSnapshot(content.getSearchBoxSampleLocation(), content.getSearchBoxWidth());
        content.multiChannelGridPanel->updateSnapshot(mcSnap,
                                                      content.getColorStyleComboBoxSelectedId(),
                                                      content.getLowImageThreshold(),
                                                      content.getDetectionThreshold(),
                                                      content.getHighImageThreshold());
    }

    std::ostringstream ss_ms_latency;
    ss_ms_latency << std::fixed << std::setprecision(2) << (static_cast<float>(content.getSearchBoxSampleLocation()) * 1000.0f) / sampleRate;
    content.rightMiddlePanel->setROISpikeLatencyText(ss_ms_latency.str());

    const float roiPeak = processor->getPeakInWindow(0, content.getSearchBoxSampleLocation(), content.getSearchBoxWidth());
    content.rightMiddlePanel->setROISpikeMagnitudeText(roiPeak >= 0.0f ? String(roiPeak, 1).toStdString() : "--");
    content.updateTriggerSummary();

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

void LfpLatencyProcessorVisualizer::loadCustomParametersFromXml(XmlElement * /*xml*/)
{
    if (processor != nullptr)
    {
        lastSeenStateRevision = processor->getStateRevision();
        content.syncFromProcessorState();
    }
}