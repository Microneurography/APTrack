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

#include "LfpLatencyProcessorEditor.h"
#include <algorithm>
#include <cmath>

static const int EDITOR_DESIRED_WIDTH = 240;

namespace
{
void styleDarkComboBox(juce::ComboBox &box)
{
    box.setJustificationType(juce::Justification::centredLeft);
    box.setColour(juce::ComboBox::backgroundColourId, juce::Colour(0xff262930));
    box.setColour(juce::ComboBox::textColourId, juce::Colour(0xffe8ecf2));
    box.setColour(juce::ComboBox::outlineColourId, juce::Colour(0xff4a4f59));
    box.setColour(juce::ComboBox::arrowColourId, juce::Colour(0xffc8cdd6));
}
} // namespace

LfpLatencyProcessorEditor::LfpLatencyProcessorEditor(GenericProcessor *parentNode, bool useDefaultParameterEditors)
    : VisualizerEditor(parentNode, "APTrack")
{
    static_cast<void>(useDefaultParameterEditors);
    processor = static_cast<LfpLatencyProcessor *>(this->getProcessor());

    setDesiredWidth(EDITOR_DESIRED_WIDTH);

    dataChannelLabel = std::make_unique<juce::Label>("DataChannelLabel", "Data");
    dataChannelLabel->setFont(juce::Font(juce::FontOptions(11.5f)));
    dataChannelLabel->setColour(juce::Label::textColourId, juce::Colour(0xffd0d6e0));
    dataChannelLabel->setJustificationType(juce::Justification::centredLeft);
    addAndMakeVisible(*dataChannelLabel);

    dataChannelBox = std::make_unique<juce::ComboBox>("DataChannelBox");
    styleDarkComboBox(*dataChannelBox);
    dataChannelBox->onChange = [this]() {
        const int id = dataChannelBox->getSelectedId();
        if (id > 0 && processor != nullptr)
        {
            processor->setDataChannelIndex(id - 1);
            processor->bumpStateRevision();
        }
    };
    addAndMakeVisible(*dataChannelBox);

    triggerChannelLabel = std::make_unique<juce::Label>("TriggerChannelLabel", "Trig");
    triggerChannelLabel->setFont(juce::Font(juce::FontOptions(11.5f)));
    triggerChannelLabel->setColour(juce::Label::textColourId, juce::Colour(0xffd0d6e0));
    triggerChannelLabel->setJustificationType(juce::Justification::centredLeft);
    addAndMakeVisible(*triggerChannelLabel);

    triggerChannelBox = std::make_unique<juce::ComboBox>("TriggerChannelBox");
    styleDarkComboBox(*triggerChannelBox);
    triggerChannelBox->onChange = [this]() {
        const int id = triggerChannelBox->getSelectedId();
        if (id > 0 && processor != nullptr)
        {
            if (processor->getTriggerSourceMode() == static_cast<int>(TriggerSourceMode::DigitalTTL))
            {
                processor->setTriggerTtlLine(id - 1);
            }
            else
            {
                processor->setTriggerChannelIndex(id - 1);
            }
            processor->bumpStateRevision();
        }
    };
    addAndMakeVisible(*triggerChannelBox);

    statusLabel = std::make_unique<juce::Label>("StatusLabel", "Swp #0 | No unit");
    statusLabel->setFont(juce::Font(juce::FontOptions(11.0f)));
    statusLabel->setColour(juce::Label::textColourId, juce::Colour(0xffc8cdd6));
    statusLabel->setJustificationType(juce::Justification::centredLeft);
    statusLabel->setBorderSize(juce::BorderSize<int>(0, 2, 0, 0));
    addAndMakeVisible(*statusLabel);

    statusPoller = std::make_unique<StatusPoller>(*this);
    statusPoller->startTimer(250);
    updateSettings();
}

LfpLatencyProcessorEditor::~LfpLatencyProcessorEditor()
{
    if (statusPoller != nullptr)
    {
        statusPoller->stopTimer();
    }
}

void LfpLatencyProcessorEditor::paint(Graphics &g)
{
    VisualizerEditor::paint(g);

    const juce::Colour ledColour = pulsePalConnected
                                       ? juce::Colour(0xff4caf50)
                                       : juce::Colour(0xff606773);
    g.setColour(ledColour);
    g.fillEllipse(10.0f, 83.0f, 8.0f, 8.0f);

    g.setColour(juce::Colour(0xffb8c0cc));
    g.setFont(juce::Font(juce::FontOptions(10.5f)));
    g.drawText("PP", 20, 78, 16, 18, juce::Justification::centredLeft, false);
}

void LfpLatencyProcessorEditor::resized()
{
    VisualizerEditor::resized();

    auto area = juce::Rectangle<int>(8, 28, std::max(0, getWidth() - 16), 76);

    auto row1 = area.removeFromTop(20);
    if (dataChannelLabel != nullptr)
    {
        dataChannelLabel->setBounds(row1.removeFromLeft(36));
    }
    if (dataChannelBox != nullptr)
    {
        dataChannelBox->setBounds(row1);
    }

    area.removeFromTop(4);
    auto row2 = area.removeFromTop(20);
    if (triggerChannelLabel != nullptr)
    {
        triggerChannelLabel->setBounds(row2.removeFromLeft(36));
    }
    if (triggerChannelBox != nullptr)
    {
        triggerChannelBox->setBounds(row2);
    }

    area.removeFromTop(6);
    auto row3 = area.removeFromTop(18);
    row3.removeFromLeft(28);
    if (statusLabel != nullptr)
    {
        statusLabel->setBounds(row3);
    }
}

void LfpLatencyProcessorEditor::updateSettings()
{
    syncControlsFromProcessor(true);
}

void LfpLatencyProcessorEditor::refreshFromProcessor()
{
    syncControlsFromProcessor(false);
}

void LfpLatencyProcessorEditor::syncControlsFromProcessor(bool forceRebuild)
{
    if (processor == nullptr)
    {
        return;
    }

    const int numChannels = processor->getTotalContinuousChannels();
    const int mode = processor->getTriggerSourceMode();
    const uint64_t rev = processor->getStateRevision();

    const bool channelsChanged = forceRebuild || (numChannels != lastNumChannels);
    const bool modeChanged = forceRebuild || (mode != lastTriggerMode);
    const bool revChanged = forceRebuild || (rev != lastStateRevision);

    if (channelsChanged && dataChannelBox != nullptr)
    {
        dataChannelBox->clear(juce::dontSendNotification);
        for (int i = 0; i < numChannels; ++i)
        {
            const ContinuousChannel *ch = processor->getContinuousChannel(i);
            const juce::String chName = (ch != nullptr) ? ch->getName() : ("Ch " + juce::String(i + 1));
            dataChannelBox->addItem(juce::String(i + 1) + ": " + chName, i + 1);
        }
    }

    if ((channelsChanged || revChanged) && dataChannelBox != nullptr)
    {
        if (numChannels > 0)
        {
            const int desiredDataId = std::clamp(processor->getDataChannelIndex(), 0, numChannels - 1) + 1;
            if (dataChannelBox->getSelectedId() != desiredDataId)
            {
                dataChannelBox->setSelectedId(desiredDataId, juce::dontSendNotification);
            }
        }
        else
        {
            dataChannelBox->setSelectedId(0, juce::dontSendNotification);
        }
    }

    const bool rebuildTrigger = modeChanged || (channelsChanged && mode == static_cast<int>(TriggerSourceMode::AnalogThreshold));
    if (rebuildTrigger && triggerChannelBox != nullptr)
    {
        triggerChannelBox->clear(juce::dontSendNotification);
        if (mode == static_cast<int>(TriggerSourceMode::DigitalTTL))
        {
            if (triggerChannelLabel != nullptr)
            {
                triggerChannelLabel->setText("TTL", juce::dontSendNotification);
            }
            for (int line = 0; line < 8; ++line)
            {
                triggerChannelBox->addItem("TTL " + juce::String(line + 1), line + 1);
            }
        }
        else
        {
            if (triggerChannelLabel != nullptr)
            {
                triggerChannelLabel->setText("Trig", juce::dontSendNotification);
            }
            for (int i = 0; i < numChannels; ++i)
            {
                const ContinuousChannel *ch = processor->getContinuousChannel(i);
                const juce::String chName = (ch != nullptr) ? ch->getName() : ("Ch " + juce::String(i + 1));
                triggerChannelBox->addItem(juce::String(i + 1) + ": " + chName, i + 1);
            }
        }
    }

    if ((rebuildTrigger || revChanged) && triggerChannelBox != nullptr)
    {
        if (mode == static_cast<int>(TriggerSourceMode::DigitalTTL))
        {
            const int desiredTtlId = std::clamp(processor->getTriggerTtlLine(), 0, 7) + 1;
            if (triggerChannelBox->getSelectedId() != desiredTtlId)
            {
                triggerChannelBox->setSelectedId(desiredTtlId, juce::dontSendNotification);
            }
        }
        else if (numChannels > 0)
        {
            const int desiredTrigId = std::clamp(processor->getTriggerChannelIndex(), 0, numChannels - 1) + 1;
            if (triggerChannelBox->getSelectedId() != desiredTrigId)
            {
                triggerChannelBox->setSelectedId(desiredTrigId, juce::dontSendNotification);
            }
        }
        else
        {
            triggerChannelBox->setSelectedId(0, juce::dontSendNotification);
        }
    }

    lastNumChannels = numChannels;
    lastTriggerMode = mode;
    lastStateRevision = rev;

    const bool connectedNow = (processor->pulsePalController != nullptr && processor->pulsePalController->isPulsePalConnected());
    const bool ppChanged = (connectedNow != pulsePalConnected);
    pulsePalConnected = connectedNow;

    const uint32_t sweepCount = processor->getCurrentTrack();
    int unitIdx = processor->getSelectedSpike();
    if (unitIdx < 0 && processor->getSpikeGroupCount() > 0)
    {
        unitIdx = 0;
    }

    juce::String statusText = "Swp #" + juce::String(sweepCount) + " | No unit";
    SpikeGroupSnapshot snap;
    if (unitIdx >= 0 && processor->getSpikeGroupSnapshot(unitIdx, snap))
    {
        const double sr = processor->getActiveDataSampleRate();
        const double safeSr = (std::isfinite(sr) && sr > 0.0) ? sr : 30000.0;
        const double latencyMs = (static_cast<double>(snap.templateSpike.spikeSampleLatency) * 1000.0) / safeSr;
        statusText = "Swp #" + juce::String(sweepCount) + " | " + juce::String(latencyMs, 1) + " ms";
    }

    if (statusLabel != nullptr && statusLabel->getText() != statusText)
    {
        statusLabel->setText(statusText, juce::dontSendNotification);
    }

    if (ppChanged)
    {
        repaint();
    }
}

Visualizer *LfpLatencyProcessorEditor::createNewCanvas()
{
    auto *proc = dynamic_cast<LfpLatencyProcessor *>(getProcessor());
    return new LfpLatencyProcessorVisualizer(proc);
}
