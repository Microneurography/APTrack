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

#include "APSearchEditor.h"
#include <algorithm>

namespace
{
constexpr int kSearchEditorWidth = 210;

void styleEditorCombo(juce::ComboBox &box)
{
    box.setJustificationType(juce::Justification::centredLeft);
    box.setColour(juce::ComboBox::backgroundColourId, juce::Colour(0xff262930));
    box.setColour(juce::ComboBox::textColourId, juce::Colour(0xffe8ecf2));
    box.setColour(juce::ComboBox::outlineColourId, juce::Colour(0xff4a4f59));
    box.setColour(juce::ComboBox::arrowColourId, juce::Colour(0xffc8cdd6));
}
} // namespace

APSearchEditor::APSearchEditor(GenericProcessor *parentNode)
    : VisualizerEditor(parentNode, "APTrack Search")
{
    processor = static_cast<APSearchProcessor *>(getProcessor());
    setDesiredWidth(kSearchEditorWidth);

    channelLabel = std::make_unique<juce::Label>("ChannelLabel", "Ch");
    channelLabel->setFont(juce::Font(juce::FontOptions(11.5f)));
    channelLabel->setColour(juce::Label::textColourId, juce::Colour(0xffd0d6e0));
    channelLabel->setJustificationType(juce::Justification::centredLeft);
    addAndMakeVisible(*channelLabel);

    channelBox = std::make_unique<juce::ComboBox>("ChannelBox");
    styleEditorCombo(*channelBox);
    channelBox->onChange = [this]() {
        const int id = channelBox->getSelectedId();
        if (id > 0 && processor != nullptr)
        {
            processor->setDataChannelIndex(id - 1);
        }
    };
    addAndMakeVisible(*channelBox);

    statusLabel = std::make_unique<juce::Label>("StatusLabel", "SNR -- | Noise --");
    statusLabel->setFont(juce::Font(juce::FontOptions(11.0f)));
    statusLabel->setColour(juce::Label::textColourId, juce::Colour(0xffc8cdd6));
    statusLabel->setJustificationType(juce::Justification::centredLeft);
    addAndMakeVisible(*statusLabel);

    syncControlsFromProcessor(true);

    statusPoller = std::make_unique<StatusPoller>(*this);
    statusPoller->startTimerHz(4);
}

APSearchEditor::~APSearchEditor()
{
    if (statusPoller)
    {
        statusPoller->stopTimer();
    }
}

void APSearchEditor::resized()
{
    VisualizerEditor::resized();

    const int margin = 10;
    const int contentW = getWidth() - 2 * margin;
    const int labelW = 26;
    const int comboW = std::max(60, contentW - labelW - 4);

    if (channelLabel)
    {
        channelLabel->setBounds(margin, 36, labelW, 22);
    }
    if (channelBox)
    {
        channelBox->setBounds(margin + labelW + 4, 36, comboW, 22);
    }
    if (statusLabel)
    {
        statusLabel->setBounds(margin, 70, contentW, 20);
    }
}

void APSearchEditor::updateSettings()
{
    VisualizerEditor::updateSettings();
    syncControlsFromProcessor(true);
}

Visualizer *APSearchEditor::createNewCanvas()
{
    return new APSearchVisualizer(processor);
}

void APSearchEditor::syncControlsFromProcessor(bool forceRebuild)
{
    if (processor == nullptr || !channelBox)
    {
        return;
    }

    const int numChannels = processor->getTotalContinuousChannels();
    if (forceRebuild || numChannels != lastNumChannels)
    {
        channelBox->clear(juce::dontSendNotification);
        for (int i = 0; i < numChannels; ++i)
        {
            const ContinuousChannel *ch = processor->getContinuousChannel(i);
            const juce::String name = (ch != nullptr) ? ch->getName() : ("Ch " + juce::String(i + 1));
            channelBox->addItem(name, i + 1);
        }
        lastNumChannels = numChannels;
    }

    if (numChannels > 0)
    {
        const int selected = std::clamp(processor->getDataChannelIndex(), 0, numChannels - 1);
        channelBox->setSelectedId(selected + 1, juce::dontSendNotification);
    }
    else
    {
        channelBox->setSelectedId(0, juce::dontSendNotification);
    }

    lastStateRevision = processor->getStateRevision();
}

void APSearchEditor::refreshFromProcessor()
{
    if (processor == nullptr)
    {
        return;
    }

    if (processor->getStateRevision() != lastStateRevision
        || processor->getTotalContinuousChannels() != lastNumChannels)
    {
        syncControlsFromProcessor(false);
    }

    if (statusLabel)
    {
        const float snr = processor->getLiveSnrRatio();
        const float noise = processor->getLiveNoiseMadUv();
        if (noise > 0.1f)
        {
            statusLabel->setText("SNR " + juce::String(snr, 1) + "x | Noise " + juce::String(noise, 1) + " uV",
                                 juce::dontSendNotification);
        }
        else
        {
            statusLabel->setText("SNR -- | Noise --", juce::dontSendNotification);
        }
    }
}
