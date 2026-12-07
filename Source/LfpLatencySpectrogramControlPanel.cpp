// LfpLatencySpectrogramControlPanel.cpp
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

#include "LfpLatencySpectrogramControlPanel.h"

LfpLatencySpectrogramControlPanel::LfpLatencySpectrogramControlPanel(LfpLatencyProcessorVisualizerContentComponent *content)
{
    outline = std::make_unique<GroupComponent>("Color control");

    imageThreshold = std::make_unique<LfpLatencyLabelHorizontalSlider>("Image Threshold");
    if (content->getExtendedColorScale())
    {
        imageThreshold->setSliderRange(0, 10, 0);
    }
    else
    {
        imageThreshold->setSliderRange(0, 100, 0);
    }
    imageThreshold->addSliderListener(content);
    imageThreshold->setSliderMaxValue(content->getHighImageThreshold(), juce::dontSendNotification);
    imageThreshold->setSliderValue(content->getDetectionThreshold(), juce::dontSendNotification);
    imageThreshold->setSliderMinValue(content->getLowImageThreshold(), juce::dontSendNotification);

    highImageThreshold = std::make_unique<LfpLatencyLabelTextEditor>("High Image Threshold");
    highImageThreshold->setTextEditorText(String(imageThreshold->getSliderMaximum()) + " uV");
    detectionThreshold = std::make_unique<LfpLatencyLabelTextEditor>("Detection Threshold");
    detectionThreshold->setTextEditorText(String(imageThreshold->getSliderValue()) + " uV");
    lowImageThreshold = std::make_unique<LfpLatencyLabelTextEditor>("Low Image Threshold");
    lowImageThreshold->setTextEditorText(String(imageThreshold->getSliderMinimum()) + " uV");

    subsamplesPerWindowSlider = std::make_unique<LfpLatencyLabelSlider>("Subsamples Per Window");
    int maxSubsample = std::round(DATA_CACHE_SIZE_SAMPLES / SPECTROGRAM_HEIGHT);
    subsamplesPerWindowSlider->setSliderRange(1, maxSubsample, 1);
    subsamplesPerWindowSlider->addSliderListener(content);
    subsamplesPerWindowSlider->setSliderValue(content->getSubsamplesPerWindow(), juce::dontSendNotification);

    startingSampleSlider = std::make_unique<LfpLatencyLabelSlider>("Starting Sample");
    startingSampleSlider->setSliderRange(0, 30000, 1);
    startingSampleSlider->addSliderListener(content);
    startingSampleSlider->setSliderValue(content->getStartingSample(), juce::dontSendNotification);

    conductionDistanceSlider = std::make_unique<LfpLatencyLabelSlider>("Conduction Distance");
    conductionDistanceSlider->setSliderRange(0, 2000, 1);
    conductionDistanceSlider->addSliderListener(content);

    searchBoxWidthSlider = std::make_unique<LfpLatencyLabelSliderNoTextBox>("Search Box Width");
    searchBoxWidthSlider->setSliderRange(1, 1000, 10);
    searchBoxWidthSlider->addSliderListener(content);
    searchBoxWidthSlider->setSliderValue(3, juce::dontSendNotification);

    addAndMakeVisible(outline.get());
    addAndMakeVisible(imageThreshold.get());
    addAndMakeVisible(highImageThreshold.get());
    addAndMakeVisible(detectionThreshold.get());
    addAndMakeVisible(lowImageThreshold.get());
    addAndMakeVisible(subsamplesPerWindowSlider.get());
    addAndMakeVisible(startingSampleSlider.get());
    addAndMakeVisible(searchBoxWidthSlider.get());
}

void LfpLatencySpectrogramControlPanel::resized()
{
    auto area = getLocalBounds();
    outline->setBounds(area);

    // Remove outline's border width
    auto borderWidth = 20;
    area.removeFromTop(borderWidth);
    area.removeFromBottom(borderWidth);
    area.removeFromLeft(borderWidth);
    area.removeFromRight(borderWidth);

    auto sliderWidth = getWidth() / 3;
    imageThreshold->setBounds(area.removeFromRight(sliderWidth));

    auto sliderItemHeight = area.getWidth() / 3;
    subsamplesPerWindowSlider->setBounds(area.removeFromLeft(sliderItemHeight));
    startingSampleSlider->setBounds(area.removeFromLeft(sliderItemHeight));
    searchBoxWidthSlider->setBounds(area.removeFromLeft(sliderItemHeight));
}

void LfpLatencySpectrogramControlPanel::setImageThresholdRange(double newMinimum, double newMaximum, double newInterval)
{
    imageThreshold->setSliderRange(newMinimum, newMaximum, newInterval);
}

void LfpLatencySpectrogramControlPanel::setHighImageThresholdText(const String &newText)
{
    highImageThreshold->setTextEditorText(newText);
}

void LfpLatencySpectrogramControlPanel::setDetectionThresholdText(const String &newText)
{
    detectionThreshold->setTextEditorText(newText);
}

void LfpLatencySpectrogramControlPanel::setLowImageThresholdText(const String &newText)
{
    lowImageThreshold->setTextEditorText(newText);
}

void LfpLatencySpectrogramControlPanel::setStartingSampleValue(double newValue, juce::NotificationType notification)
{
    startingSampleSlider->setSliderValue(newValue, notification);
}

void LfpLatencySpectrogramControlPanel::setSubsamplesPerWindowValue(double newValue, juce::NotificationType notification)
{
    subsamplesPerWindowSlider->setSliderValue(newValue, notification);
}

double LfpLatencySpectrogramControlPanel::getSubsamplesPerWindowValue() const
{
    return subsamplesPerWindowSlider->getSliderValue();
}

double LfpLatencySpectrogramControlPanel::getSubsamplesPerWindowMaximum() const
{
    return subsamplesPerWindowSlider->getSliderMaximum();
}

double LfpLatencySpectrogramControlPanel::getSubsamplesPerWindowMinimum() const
{
    return subsamplesPerWindowSlider->getSliderMinimum();
}

void LfpLatencySpectrogramControlPanel::changeSubsamplesPerWindowValue(double deltaValue)
{
    setSubsamplesPerWindowValue(getSubsamplesPerWindowValue() + deltaValue, juce::sendNotificationSync);
}

double LfpLatencySpectrogramControlPanel::getStartingSampleValue() const
{
    return startingSampleSlider->getSliderValue();
}

double LfpLatencySpectrogramControlPanel::getStartingSampleMaximum() const
{
    return startingSampleSlider->getSliderMaximum();
}

double LfpLatencySpectrogramControlPanel::getStartingSampleMinimum() const
{
    return startingSampleSlider->getSliderMinimum();
}

void LfpLatencySpectrogramControlPanel::changeStartingSampleValue(double deltaValue)
{
    setStartingSampleValue(getStartingSampleValue() + deltaValue, juce::sendNotificationSync);
}

double LfpLatencySpectrogramControlPanel::getImageThresholdMaxValue() const
{
    return imageThreshold->getSliderMaxValue();
}

void LfpLatencySpectrogramControlPanel::setDetectionThresholdValue(double newValue, juce::NotificationType notification)
{
    if (newValue > imageThreshold->getSliderMaxValue())
    {
        imageThreshold->setSliderMaxValue(newValue, notification);
    }
    if (newValue < imageThreshold->getSliderMinValue())
    {
        imageThreshold->setSliderMinValue(newValue, notification);
    }
    imageThreshold->setSliderValue(newValue, notification);
}

void LfpLatencySpectrogramControlPanel::setImageThresholdMaxValue(double newValue, juce::NotificationType notification)
{
    imageThreshold->setSliderMaxValue(newValue, notification);
}

void LfpLatencySpectrogramControlPanel::changeImageThresholdMaxValue(double deltaValue)
{
    setImageThresholdMaxValue(getImageThresholdMaxValue() + deltaValue, juce::sendNotificationSync);
}

double LfpLatencySpectrogramControlPanel::getImageThresholdMinValue() const
{
    return imageThreshold->getSliderMinValue();
}

void LfpLatencySpectrogramControlPanel::setImageThresholdMinValue(double newValue, juce::NotificationType notification)
{
    imageThreshold->setSliderMinValue(newValue, notification);
}

void LfpLatencySpectrogramControlPanel::changeImageThresholdMinValue(double deltaValue)
{
    setImageThresholdMinValue(getImageThresholdMinValue() + deltaValue, juce::sendNotificationSync);
}

double LfpLatencySpectrogramControlPanel::getImageThresholdMaximum() const
{
    return imageThreshold->getSliderMaximum();
}

double LfpLatencySpectrogramControlPanel::getImageThresholdMinimum() const
{
    return imageThreshold->getSliderMinimum();
}

void LfpLatencySpectrogramControlPanel::setSearchBoxWidthValue(double newValue, juce::NotificationType notification)
{
    searchBoxWidthSlider->setSliderValue(newValue, notification);
}
