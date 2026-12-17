// LfpLatencyOtherControlPanel.cpp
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
#include "LfpLatencyOtherControlPanel.h"

LfpLatencyOtherControlPanel::LfpLatencyOtherControlPanel(LfpLatencyProcessorVisualizerContentComponent *content)
{
    options = new TextButton("Options");
    options->addListener(content);
    options->setColour(TextButton::ColourIds::buttonColourId, juce::Colour(0xff3c4452));
    options->setColour(TextButton::ColourIds::textColourOffId, juce::Colour(0xffe8ecf2));

    triggerSummaryLabel = std::make_unique<Label>("TriggerSummary", "Trig: --");
    triggerSummaryLabel->setColour(Label::textColourId, juce::Colour(0xffd0d6e0));
    triggerSummaryLabel->setFont(juce::Font(juce::FontOptions(11.5f)));
    triggerSummaryLabel->setJustificationType(juce::Justification::centredLeft);
    triggerSummaryLabel->setMinimumHorizontalScale(0.75f);

    addAndMakeVisible(triggerSummaryLabel.get());
    addAndMakeVisible(options);
}

void LfpLatencyOtherControlPanel::paint(Graphics &g)
{
    const auto bounds = getLocalBounds().toFloat();
    g.setColour(juce::Colour(0xff343840));
    g.fillRoundedRectangle(bounds, 4.0f);
    g.setColour(juce::Colour(0xff4a4f59));
    g.drawRoundedRectangle(bounds.reduced(0.5f), 4.0f, 1.0f);
}

void LfpLatencyOtherControlPanel::resized()
{
    auto area = getLocalBounds().reduced(6);

    const int buttonWidth = 96;
    const int buttonHeight = 24;
    if (options != nullptr)
    {
        options->setBounds(area.removeFromRight(buttonWidth).withSizeKeepingCentre(buttonWidth, buttonHeight));
    }

    area.removeFromRight(6);
    if (triggerSummaryLabel != nullptr)
    {
        triggerSummaryLabel->setBounds(area);
    }
}

void LfpLatencyOtherControlPanel::setTriggerSummaryText(const String &text)
{
    if (triggerSummaryLabel != nullptr)
    {
        triggerSummaryLabel->setText(text, juce::dontSendNotification);
    }
}

Rectangle<int> LfpLatencyOtherControlPanel::getOptionsBoundsInPanelParent() const
{
    return getBoundsInPanelParent(options != nullptr ? options->getBounds() : Rectangle<int>());
}

Rectangle<int> LfpLatencyOtherControlPanel::getSetupBoundsInPanelParent() const
{
    return getBoundsInPanelParent(setup != nullptr ? setup->getBounds() : (options != nullptr ? options->getBounds() : Rectangle<int>()));
}

std::map<String, Rectangle<int>> LfpLatencyOtherControlPanel::getTableBounds() const
{
    auto area = getLocalBounds();
    auto borderWidth = 20;
    area = area.withSizeKeepingCentre(getWidth() - 2 * borderWidth, getHeight() - 2 * borderWidth);
    auto buttonHeight = 24;
    area.removeFromTop(buttonHeight);

    std::map<String, Rectangle<int>> bounds;

    auto verticalSpaceBetween = 5;
    area.removeFromTop(verticalSpaceBetween);

    bounds["spikeTracker"] = area;

    for (auto it = bounds.begin(); it != bounds.end(); it++)
    {
        it->second = getBoundsInPanelParent(it->second);
    }
    return bounds;
}

Rectangle<int> LfpLatencyOtherControlPanel::getBoundsInPanelParent(const Rectangle<int> &bounds) const
{
    auto panelBounds = getBounds();
    auto result = bounds;

    result.setX(bounds.getX() + panelBounds.getX());
    result.setY(bounds.getY() + panelBounds.getY());

    return result;
}

/*
int LfpLatencyOtherControlPanel::getColorStyleSelectedId() const
{
    return colorStyle->getComboBoxSelectedId();
}

int LfpLatencyOtherControlPanel::getTriggerChannelSelectedId() const
{
    return triggerChannel->getComboBoxSelectedId();
}

void LfpLatencyOtherControlPanel::setTriggerChannelSelectedId(int newItemId)
{
    triggerChannel->setComboBoxSelectedId(newItemId);
}

void LfpLatencyOtherControlPanel::clearTriggerChannel()
{
    triggerChannel->clearComboBox();
}

void LfpLatencyOtherControlPanel::addTriggerChannelSectionHeading(const String& headingName)
{
    triggerChannel->addComboBoxSectionHeading(headingName);
}

void LfpLatencyOtherControlPanel::addTriggerChannelItem(const String& newItemText, int newItemId)
{
    triggerChannel->addComboBoxItem(newItemText, newItemId);
}

int LfpLatencyOtherControlPanel::getTriggerChannelNumItems() const
{
    return triggerChannel->getComboBoxNumItems();
}

int LfpLatencyOtherControlPanel::getDataChannelSelectedId() const
{
    return dataChannel->getComboBoxSelectedId();
}

void LfpLatencyOtherControlPanel::setDataChannelSelectedId(int newItemId)
{
    dataChannel->setComboBoxSelectedId(newItemId);
}

void LfpLatencyOtherControlPanel::clearDataChannel()
{
    dataChannel->clearComboBox();
}

void LfpLatencyOtherControlPanel::addDataChannelSectionHeading(const String& headingName)
{
    dataChannel->addComboBoxSectionHeading(headingName);
}

void LfpLatencyOtherControlPanel::addDataChannelItem(const String& newItemText, int newItemId)
{
    dataChannel->addComboBoxItem(newItemText, newItemId);
}

int LfpLatencyOtherControlPanel::getDataChannelNumItems() const
{
    return dataChannel->getComboBoxNumItems();
}

bool LfpLatencyOtherControlPanel::getTrackSpikeToggleState() const
{
    return trackSpike->getToggleButtonState();
}

bool LfpLatencyOtherControlPanel::getTrackThresholdToggleState() const
{
    return trackThreshold->getToggleButtonState();
}

void LfpLatencyOtherControlPanel::setTrackThresholdEnabled(bool shouldBeEnabled)
{
    trackThreshold->setEnabled(shouldBeEnabled);
    if (!shouldBeEnabled)
    {
        trackThreshold->setToggleButtonState(shouldBeEnabled, sendNotification);
    }
}
*/
