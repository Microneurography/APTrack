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
#include "SpikeGroupTableContent.h"
#include <algorithm>
#include <iomanip>
#include <sstream>

int SpikeGroupTableContent::getNumRows()
{
    return this->processor ? this->processor->getSpikeGroupCount() : 0;
}

SpikeGroupTableContent::SpikeGroupTableContent(LfpLatencyProcessor *processor)
    : processor(processor)
{
}

SpikeGroupTableContent::~SpikeGroupTableContent()
{
}

void SpikeGroupTableContent::setOnTableChanged(std::function<void()> callback)
{
    onTableChanged = std::move(callback);
}

void SpikeGroupTableContent::paintCell(Graphics &g, int rowNumber, int columnId, int width, int height, bool /*rowIsSelected*/)
{
    if (columnId == Columns::spike_id_info)
    {
        g.setColour(getSpikeGroupColour(rowNumber));
        g.fillEllipse(5.0f, static_cast<float>(height - 8) / 2.0f, 8.0f, 8.0f);

        g.setColour(juce::Colour(0xffe8ecf2));
        g.setFont(juce::Font(juce::FontOptions(12.0f)));
        auto text = std::to_string(rowNumber + 1);
        g.drawText(text, 17, 0, std::max(0, width - 19), height, juce::Justification::centredLeft, true);
    }
}

void SpikeGroupTableContent::paintRowBackground(Graphics &g, int rowNumber, int width, int height, bool rowIsSelected)
{
    g.fillAll((rowNumber % 2 == 0) ? juce::Colour(0xff2e323a) : juce::Colour(0xff353a44));
    if (rowIsSelected)
    {
        g.fillAll(getSpikeGroupColour(rowNumber).withAlpha(0.22f));
    }

    g.setColour(juce::Colour(0xff23262d));
    g.fillRect(0, height - 1, width, 1);
}

Component *SpikeGroupTableContent::refreshComponentForCell(int rowNumber, int columnId, bool /*rowIsSelected*/, Component *existingComponentToUpdate)
{
    if (processor != nullptr && rowNumber >= 0 && rowNumber < getNumRows())
    {
        SpikeGroupSnapshot snapshot;
        if (!processor->getSpikeGroupSnapshot(rowNumber, snapshot))
        {
            return nullptr;
        }

        if (columnId == Columns::delete_button)
        {
            auto *deleteButton = dynamic_cast<DeleteComponent *>(existingComponentToUpdate);
            if (deleteButton == nullptr)
            {
                deleteButton = new DeleteComponent(*this, rowNumber, processor);
            }
            deleteButton->setSpikeID(rowNumber);
            return deleteButton;
        }
        if (columnId == Columns::track_spike_button)
        {
            auto *selectionBox = dynamic_cast<SelectableColumnComponent *>(existingComponentToUpdate);
            if (selectionBox == nullptr)
            {
                selectionBox = new SelectableColumnComponent(*this, rowNumber, SpikeGroupTableContent::SelectableColumnComponent::Action::ACTIVATE_SPIKE, processor);
            }
            selectionBox->setSpikeID(rowNumber);
            selectionBox->setToggleState(snapshot.isActive, juce::NotificationType::dontSendNotification);
            return selectionBox;
        }
        if (columnId == Columns::threshold_spike_button)
        {
            auto *selectionBox = dynamic_cast<SelectableColumnComponent *>(existingComponentToUpdate);
            if (selectionBox == nullptr)
            {
                selectionBox = new SelectableColumnComponent(*this, rowNumber, SpikeGroupTableContent::SelectableColumnComponent::Action::TRACK_SPIKE, processor);
            }
            selectionBox->setSpikeID(rowNumber);
            selectionBox->setToggleState(snapshot.isTracking, juce::NotificationType::dontSendNotification);
            return selectionBox;
        }
        if (columnId == Columns::location_info)
        {
            auto *label = dynamic_cast<UpdatingTextColumnComponent *>(existingComponentToUpdate);
            if (label == nullptr)
            {
                label = new UpdatingTextColumnComponent(*this, rowNumber, columnId);
            }

            double sampleRate = 30000.0;
            auto streams = this->processor->getDataStreams();
            if (!streams.isEmpty() && streams[0]->getSampleRate() > 0.0f)
            {
                sampleRate = streams[0]->getSampleRate();
            }

            std::ostringstream ss_ms_latency;
            ss_ms_latency << std::fixed << std::setprecision(2) << (snapshot.templateSpike.spikeSampleLatency * 1000.0) / sampleRate;
            label->setText(ss_ms_latency.str() + "ms", juce::NotificationType::dontSendNotification);
            return label;
        }
        if (columnId == Columns::firing_probability_info)
        {
            auto *label = dynamic_cast<UpdatingTextColumnComponent *>(existingComponentToUpdate);
            if (label == nullptr)
            {
                label = new UpdatingTextColumnComponent(*this, rowNumber, columnId);
            }
            if (snapshot.recentTrials == 0)
            {
                label->setText("-", juce::NotificationType::dontSendNotification);
            }
            else
            {
                label->setText(std::to_string((100 * snapshot.recentHits) / snapshot.recentTrials) + "% (" + std::to_string(snapshot.recentHits) + "/" + std::to_string(snapshot.recentTrials) + ")",
                               juce::NotificationType::dontSendNotification);
            }
            return label;
        }
        if (columnId == Columns::threshold_info)
        {
            auto *label = dynamic_cast<UpdatingTextColumnComponent *>(existingComponentToUpdate);
            if (label == nullptr)
            {
                label = new UpdatingTextColumnComponent(*this, rowNumber, columnId);
            }
            std::ostringstream ss_threshold;
            ss_threshold << std::fixed << std::setprecision(2) << snapshot.templateSpike.threshold;
            label->setText(ss_threshold.str(), juce::NotificationType::dontSendNotification);
            return label;
        }
        if (columnId == Columns::pct50stimulus)
        {
            auto *label = dynamic_cast<UpdatingTextColumnComponent *>(existingComponentToUpdate);
            if (label == nullptr)
            {
                label = new UpdatingTextColumnComponent(*this, rowNumber, columnId);
            }
            if (snapshot.stimulusVoltage50pct != -1.0f)
            {
                std::ostringstream ss_threshold;
                ss_threshold << std::fixed << std::setprecision(2) << snapshot.stimulusVoltage50pct << " V";
                label->setText(ss_threshold.str(), juce::NotificationType::dontSendNotification);
            }
            else
            {
                label->setText("...", juce::NotificationType::dontSendNotification);
            }
            return label;
        }
        if (columnId == Columns::channel_info)
        {
            auto *label = dynamic_cast<UpdatingTextColumnComponent *>(existingComponentToUpdate);
            if (label == nullptr)
            {
                label = new UpdatingTextColumnComponent(*this, rowNumber, columnId);
            }
            std::string chText = snapshot.primaryChannelName.empty() ? "--" : snapshot.primaryChannelName;
            if (snapshot.consistentChannelCount > 1)
            {
                chText += " (+" + std::to_string(snapshot.consistentChannelCount - 1) + ")";
            }
            label->setText(chText, juce::NotificationType::dontSendNotification);
            return label;
        }
    }
    return nullptr;
}

void SpikeGroupTableContent::buttonClicked(juce::Button *button)
{
    button->getToggleState();
}

SpikeGroupTableContent::UpdatingTextColumnComponent::UpdatingTextColumnComponent(SpikeGroupTableContent &tcon, int /*rowNumber*/, int /*columnNumber*/)
    : owner(tcon)
{
    setColour(juce::Label::textColourId, juce::Colour(0xffe8ecf2));
    setFont(juce::Font(juce::FontOptions(12.0f)));
}

SpikeGroupTableContent::UpdatingTextColumnComponent::~UpdatingTextColumnComponent()
{
}

SpikeGroupTableContent::SelectableColumnComponent::SelectableColumnComponent(SpikeGroupTableContent &tcon, int spikeID, Action action, LfpLatencyProcessor *processor)
    : processor(processor), owner(tcon), spikeID(spikeID), action(action)
{
    this->addListener(this);
}

void SpikeGroupTableContent::SelectableColumnComponent::buttonClicked(juce::Button *b)
{
    auto newSpikeID = -1;
    if (b->getToggleState())
        newSpikeID = spikeID;

    if (processor != nullptr)
    {
        if (action == Action::ACTIVATE_SPIKE)
            processor->setSelectedSpike(newSpikeID);
        else if (action == Action::TRACK_SPIKE)
            processor->setTrackingSpike(newSpikeID);
    }

    if (owner.onTableChanged)
    {
        owner.onTableChanged();
    }
}

void SpikeGroupTableContent::SelectableColumnComponent::setSpikeID(int id)
{
    this->spikeID = id;
}

SpikeGroupTableContent::SelectableColumnComponent::~SelectableColumnComponent()
{
    this->removeListener(this);
}

SpikeGroupTableContent::DeleteComponent::DeleteComponent(SpikeGroupTableContent &tcon, int spikeID, LfpLatencyProcessor *processor)
    : juce::TextButton("X"), owner(tcon), processor(processor), spikeID(spikeID)
{
    setColour(TextButton::ColourIds::buttonColourId, juce::Colour(0xff4a3337));
    setColour(TextButton::ColourIds::textColourOffId, juce::Colour(0xffffb4ab));
    setTooltip("Delete spike group");
    addListener(this);
}

SpikeGroupTableContent::DeleteComponent::~DeleteComponent()
{
    removeListener(this);
}

void SpikeGroupTableContent::DeleteComponent::setSpikeID(int id)
{
    this->spikeID = id;
}

void SpikeGroupTableContent::DeleteComponent::buttonClicked(juce::Button *)
{
    if (processor != nullptr && spikeID >= 0)
    {
        processor->removeSpikeGroup(spikeID);
        if (owner.onTableChanged)
        {
            owner.onTableChanged();
        }
    }
}