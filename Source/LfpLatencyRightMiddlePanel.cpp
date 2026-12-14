// LfpLatencyRightMiddlePanel.cpp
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

#include "LfpLatencyRightMiddlePanel.h"

namespace
{
void configureDarkHorizontalSlider(Slider &slider,
                                 Label &label,
                                 const String &labelText,
                                 const String &tooltipText,
                                 Slider::Listener *listener)
{
    slider.setSliderStyle(Slider::LinearHorizontal);
    slider.setTextBoxStyle(Slider::TextBoxRight, false, 62, 18);
    slider.setTextValueSuffix(" ms");
    slider.setName(labelText);
    slider.setTooltip(tooltipText);
    slider.setColour(Slider::backgroundColourId, juce::Colour(0xff262930));
    slider.setColour(Slider::trackColourId, juce::Colour(0xff6b8afd));
    slider.setColour(Slider::thumbColourId, juce::Colour(0xffe8ecf2));
    slider.setColour(Slider::textBoxTextColourId, juce::Colour(0xffe8ecf2));
    slider.setColour(Slider::textBoxBackgroundColourId, juce::Colour(0xff262930));
    slider.setColour(Slider::textBoxOutlineColourId, juce::Colour(0xff4a4f59));
    slider.setColour(Slider::textBoxHighlightColourId, juce::Colour(0xff3d6fa5));
    slider.addListener(listener);

    label.setText(labelText, juce::dontSendNotification);
    label.setFont(juce::Font(juce::FontOptions(11.5f)));
    label.setColour(Label::textColourId, juce::Colour(0xffd0d6e0));
    label.setJustificationType(juce::Justification::centred);
    label.setMinimumHorizontalScale(0.75f);
}
} // namespace

LfpLatencyRightMiddlePanel::LfpLatencyRightMiddlePanel(LfpLatencyProcessorVisualizerContentComponent *content)
{
    ROISpikeLatency = new LfpLatencyLabelTextEditor("ROI Spike Location");
    ROISpikeMagnitude = new LfpLatencyLabelTextEditor("ROI Spike Value");
    triggerThreshold = new LfpLatencyLabelSlider("Trigger Threshold");

    triggerThreshold->setSliderRange(0.1, 150.0);
    triggerThreshold->setSliderValue(2.5, juce::dontSendNotification);
    triggerThreshold->addSliderListener(this);
    if (content != nullptr)
    {
        triggerThreshold->addSliderListener(content);
    }

    refractoryLabel = std::make_unique<Label>("RefractoryLabel");
    refractorySlider = std::make_unique<Slider>();
    configureDarkHorizontalSlider(*refractorySlider,
                                *refractoryLabel,
                                "Refractory (ms)",
                                "Minimum interval after a trigger before re-triggering",
                                this);
    refractorySlider->setRange(1.0, 2000.0, 1.0);
    refractorySlider->setSkewFactor(0.4);
    refractorySlider->setNumDecimalPlacesToDisplay(0);
    refractorySlider->setValue(200.0, juce::dontSendNotification);

    blankingLabel = std::make_unique<Label>("BlankingLabel");
    blankingSlider = std::make_unique<Slider>();
    configureDarkHorizontalSlider(*blankingSlider,
                                *blankingLabel,
                                "Blanking (ms)",
                                "Post-stimulus artifact blanking duration",
                                this);
    blankingSlider->setRange(0.0, 50.0, 0.5);
    blankingSlider->setNumDecimalPlacesToDisplay(1);
    blankingSlider->setValue(5.0, juce::dontSendNotification);

    addAndMakeVisible(ROISpikeLatency);
    addAndMakeVisible(ROISpikeMagnitude);
    addAndMakeVisible(triggerThreshold);
    addAndMakeVisible(refractoryLabel.get());
    addAndMakeVisible(refractorySlider.get());
    addAndMakeVisible(blankingLabel.get());
    addAndMakeVisible(blankingSlider.get());
}

LfpLatencyRightMiddlePanel::~LfpLatencyRightMiddlePanel()
{
    if (refractorySlider != nullptr)
    {
        refractorySlider->removeListener(this);
    }
    if (blankingSlider != nullptr)
    {
        blankingSlider->removeListener(this);
    }
}

void LfpLatencyRightMiddlePanel::resized()
{
    auto area = getLocalBounds();
    constexpr int itemHeight = 22;
    constexpr int triggerThresholdHeight = 52;
    constexpr int gap = 4;

    area.removeFromTop(gap);
    ROISpikeLatency->setBounds(area.removeFromTop(itemHeight));
    area.removeFromTop(gap);
    ROISpikeMagnitude->setBounds(area.removeFromTop(itemHeight));
    area.removeFromTop(gap);
    triggerThreshold->setBounds(area.removeFromTop(triggerThresholdHeight));
    area.removeFromTop(gap);

    auto refractoryRow = area.removeFromTop(itemHeight);
    const int labelWidth = refractoryRow.getWidth() / 3;
    if (refractoryLabel != nullptr)
    {
        refractoryLabel->setBounds(refractoryRow.removeFromLeft(labelWidth));
    }
    if (refractorySlider != nullptr)
    {
        refractorySlider->setBounds(refractoryRow);
    }

    area.removeFromTop(gap);
    auto blankingRow = area.removeFromTop(itemHeight);
    if (blankingLabel != nullptr)
    {
        blankingLabel->setBounds(blankingRow.removeFromLeft(labelWidth));
    }
    if (blankingSlider != nullptr)
    {
        blankingSlider->setBounds(blankingRow);
    }
}

void LfpLatencyRightMiddlePanel::sliderValueChanged(Slider *slider)
{
    if (slider == nullptr)
    {
        return;
    }

    if (slider == refractorySlider.get())
    {
        if (onRefractoryMsChanged)
        {
            onRefractoryMsChanged(static_cast<float>(refractorySlider->getValue()));
        }
    }
    else if (slider == blankingSlider.get())
    {
        if (onArtifactBlankingMsChanged)
        {
            onArtifactBlankingMsChanged(static_cast<float>(blankingSlider->getValue()));
        }
    }
    else if (slider->getParentComponent() == triggerThreshold)
    {
        if (onTriggerThresholdChanged)
        {
            onTriggerThresholdChanged(static_cast<float>(slider->getValue()));
        }
    }
}

void LfpLatencyRightMiddlePanel::setROISpikeLatencyText(const String &newText)
{
    ROISpikeLatency->setTextEditorText(newText + " ms");
}

void LfpLatencyRightMiddlePanel::setROISpikeMagnitudeText(const String &newText)
{
    ROISpikeMagnitude->setTextEditorText(newText + " uV");
}

double LfpLatencyRightMiddlePanel::getTriggerThresholdValue() const
{
    return triggerThreshold->getSliderValue();
}

void LfpLatencyRightMiddlePanel::setTriggerThresholdValue(double val, juce::NotificationType notification)
{
    triggerThreshold->setSliderValue(val, notification);
}

void LfpLatencyRightMiddlePanel::setTriggerThresholdEnabled(bool enabled)
{
    triggerThreshold->setEnabled(enabled);
}

float LfpLatencyRightMiddlePanel::getRefractoryMsValue() const
{
    return refractorySlider != nullptr ? static_cast<float>(refractorySlider->getValue()) : 200.0f;
}

void LfpLatencyRightMiddlePanel::setRefractoryMsValue(float ms, juce::NotificationType notification)
{
    if (refractorySlider != nullptr)
    {
        refractorySlider->setValue(static_cast<double>(ms), notification);
    }
}

float LfpLatencyRightMiddlePanel::getArtifactBlankingMsValue() const
{
    return blankingSlider != nullptr ? static_cast<float>(blankingSlider->getValue()) : 5.0f;
}

void LfpLatencyRightMiddlePanel::setArtifactBlankingMsValue(float ms, juce::NotificationType notification)
{
    if (blankingSlider != nullptr)
    {
        blankingSlider->setValue(static_cast<double>(ms), notification);
    }
}
