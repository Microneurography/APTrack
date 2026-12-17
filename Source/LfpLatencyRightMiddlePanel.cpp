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
#include <algorithm>
#include <cmath>

namespace
{
void configureDarkHorizontalSlider(Slider &slider,
                                 Label &label,
                                 const String &labelText,
                                 const String &tooltipText,
                                 const String &suffix,
                                 Slider::Listener *listener)
{
    slider.setSliderStyle(Slider::LinearHorizontal);
    slider.setTextBoxStyle(Slider::TextBoxRight, false, 62, 18);
    if (suffix.isNotEmpty())
    {
        slider.setTextValueSuffix(suffix);
    }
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

String formatCompactAmplitude(float v)
{
    if (!std::isfinite(v) || v < 0.0f)
    {
        return "--";
    }
    if (v >= 100.0f)
    {
        return String(v, 0);
    }
    if (v >= 10.0f)
    {
        return String(v, 1);
    }
    return String(v, 2);
}
} // namespace

LfpLatencyRightMiddlePanel::LfpLatencyRightMiddlePanel(LfpLatencyProcessorVisualizerContentComponent * /*content*/)
{
    ROISpikeLatency = new LfpLatencyLabelTextEditor("ROI Spike Location");
    ROISpikeMagnitude = new LfpLatencyLabelTextEditor("ROI Spike Value");

    triggerThresholdLabel = std::make_unique<Label>("TriggerThresholdLabel");
    triggerThresholdSlider = std::make_unique<Slider>();
    configureDarkHorizontalSlider(*triggerThresholdSlider,
                                  *triggerThresholdLabel,
                                  "Trigger Thresh",
                                  "Analog stimulus trigger threshold (max scales automatically from channel signal)",
                                  "",
                                  this);
    triggerThresholdSlider->setRange(0.01, 150.0, 0.01);
    triggerThresholdSlider->setSkewFactor(0.45);
    triggerThresholdSlider->setNumDecimalPlacesToDisplay(2);
    triggerThresholdSlider->setValue(2.5, juce::dontSendNotification);

    sampleNoiseButton = std::make_unique<TextButton>("Sample Noise");
    sampleNoiseButton->setTooltip("Sample trigger channel noise for 2 s (triggers muted) to auto-calibrate threshold and scale");
    sampleNoiseButton->setColour(TextButton::buttonColourId, juce::Colour(0xff3c4452));
    sampleNoiseButton->setColour(TextButton::textColourOffId, juce::Colour(0xffe8ecf2));
    sampleNoiseButton->addListener(this);

    autoCalOnStartToggle = std::make_unique<ToggleButton>("Auto on start");
    autoCalOnStartToggle->setTooltip("Automatically sample noise for 2 s when acquisition starts before arming triggers");
    autoCalOnStartToggle->setColour(ToggleButton::textColourId, juce::Colour(0xffd0d6e0));
    autoCalOnStartToggle->setColour(ToggleButton::tickColourId, juce::Colour(0xff6b8afd));
    autoCalOnStartToggle->setColour(ToggleButton::tickDisabledColourId, juce::Colour(0xff707784));
    autoCalOnStartToggle->setToggleState(true, juce::dontSendNotification);
    autoCalOnStartToggle->addListener(this);

    triggerStatsLabel = std::make_unique<Label>("TriggerStatsLabel", "Noise: --  Peak: --  Max: 150");
    triggerStatsLabel->setFont(juce::Font(juce::FontOptions(10.5f)));
    triggerStatsLabel->setColour(Label::textColourId, juce::Colour(0xff9ea7b8));
    triggerStatsLabel->setJustificationType(juce::Justification::centredLeft);
    triggerStatsLabel->setMinimumHorizontalScale(0.75f);

    refractoryLabel = std::make_unique<Label>("RefractoryLabel");
    refractorySlider = std::make_unique<Slider>();
    configureDarkHorizontalSlider(*refractorySlider,
                                  *refractoryLabel,
                                  "Refractory (ms)",
                                  "Minimum interval after a trigger before re-triggering",
                                  " ms",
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
                                  " ms",
                                  this);
    blankingSlider->setRange(0.0, 50.0, 0.5);
    blankingSlider->setNumDecimalPlacesToDisplay(1);
    blankingSlider->setValue(5.0, juce::dontSendNotification);

    addAndMakeVisible(ROISpikeLatency);
    addAndMakeVisible(ROISpikeMagnitude);
    addAndMakeVisible(triggerThresholdLabel.get());
    addAndMakeVisible(triggerThresholdSlider.get());
    addAndMakeVisible(sampleNoiseButton.get());
    addAndMakeVisible(autoCalOnStartToggle.get());
    addAndMakeVisible(triggerStatsLabel.get());
    addAndMakeVisible(refractoryLabel.get());
    addAndMakeVisible(refractorySlider.get());
    addAndMakeVisible(blankingLabel.get());
    addAndMakeVisible(blankingSlider.get());
}

LfpLatencyRightMiddlePanel::~LfpLatencyRightMiddlePanel()
{
    if (triggerThresholdSlider != nullptr)
    {
        triggerThresholdSlider->removeListener(this);
    }
    if (sampleNoiseButton != nullptr)
    {
        sampleNoiseButton->removeListener(this);
    }
    if (autoCalOnStartToggle != nullptr)
    {
        autoCalOnStartToggle->removeListener(this);
    }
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
    constexpr int statsHeight = 16;
    constexpr int gap = 4;
    const int labelWidth = area.getWidth() / 3;

    area.removeFromTop(gap);
    ROISpikeLatency->setBounds(area.removeFromTop(itemHeight));
    area.removeFromTop(gap);
    ROISpikeMagnitude->setBounds(area.removeFromTop(itemHeight));
    area.removeFromTop(gap + 2);

    auto trigRow = area.removeFromTop(itemHeight);
    if (triggerThresholdLabel != nullptr)
    {
        triggerThresholdLabel->setBounds(trigRow.removeFromLeft(labelWidth));
    }
    if (triggerThresholdSlider != nullptr)
    {
        triggerThresholdSlider->setBounds(trigRow);
    }

    area.removeFromTop(gap);
    auto calRow = area.removeFromTop(itemHeight);
    if (sampleNoiseButton != nullptr)
    {
        sampleNoiseButton->setBounds(calRow.removeFromLeft(132));
    }
    calRow.removeFromLeft(6);
    if (autoCalOnStartToggle != nullptr)
    {
        autoCalOnStartToggle->setBounds(calRow);
    }

    area.removeFromTop(2);
    if (triggerStatsLabel != nullptr)
    {
        triggerStatsLabel->setBounds(area.removeFromTop(statsHeight));
    }

    area.removeFromTop(gap + 2);
    auto refractoryRow = area.removeFromTop(itemHeight);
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
    else if (slider == triggerThresholdSlider.get())
    {
        if (onTriggerThresholdChanged)
        {
            onTriggerThresholdChanged(static_cast<float>(triggerThresholdSlider->getValue()));
        }
    }
}

void LfpLatencyRightMiddlePanel::buttonClicked(Button *button)
{
    if (button == nullptr)
    {
        return;
    }

    if (button == sampleNoiseButton.get())
    {
        if (onSampleNoiseClicked)
        {
            onSampleNoiseClicked();
        }
    }
    else if (button == autoCalOnStartToggle.get())
    {
        if (onAutoCalibrateOnStartChanged)
        {
            onAutoCalibrateOnStartChanged(autoCalOnStartToggle->getToggleState());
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
    return triggerThresholdSlider != nullptr ? triggerThresholdSlider->getValue() : 2.5;
}

void LfpLatencyRightMiddlePanel::setTriggerThresholdRange(double minVal, double maxVal)
{
    if (triggerThresholdSlider == nullptr)
    {
        return;
    }

    const double safeMin = std::isfinite(minVal) ? std::max(0.01, minVal) : 0.01;
    const double safeMax = std::isfinite(maxVal) ? std::max(safeMin + 0.99, maxVal) : 150.0;
    const double curMin = triggerThresholdSlider->getMinimum();
    const double curMax = triggerThresholdSlider->getMaximum();

    if (std::abs(curMin - safeMin) < 1e-6 && std::abs(curMax - safeMax) < 1e-6)
    {
        return;
    }

    const double curVal = triggerThresholdSlider->getValue();
    const double step = (safeMax >= 500.0) ? 0.5 : ((safeMax >= 50.0) ? 0.1 : 0.01);
    triggerThresholdSlider->setRange(safeMin, safeMax, step);
    triggerThresholdSlider->setNumDecimalPlacesToDisplay(safeMax >= 50.0 ? 1 : 2);
    triggerThresholdSlider->setValue(std::clamp(curVal, safeMin, safeMax), juce::dontSendNotification);
}

void LfpLatencyRightMiddlePanel::setTriggerThresholdValue(double val, juce::NotificationType notification)
{
    if (triggerThresholdSlider == nullptr || !std::isfinite(val))
    {
        return;
    }

    if (val > triggerThresholdSlider->getMaximum())
    {
        setTriggerThresholdRange(triggerThresholdSlider->getMinimum(), val * 1.25);
    }
    triggerThresholdSlider->setValue(std::clamp(val, triggerThresholdSlider->getMinimum(), triggerThresholdSlider->getMaximum()),
                                     notification);
}

void LfpLatencyRightMiddlePanel::setTriggerThresholdEnabled(bool enabled)
{
    if (triggerThresholdSlider != nullptr)
    {
        triggerThresholdSlider->setEnabled(enabled);
    }
    if (triggerThresholdLabel != nullptr)
    {
        triggerThresholdLabel->setAlpha(enabled ? 1.0f : 0.5f);
    }
    if (sampleNoiseButton != nullptr)
    {
        sampleNoiseButton->setEnabled(enabled);
    }
    if (autoCalOnStartToggle != nullptr)
    {
        autoCalOnStartToggle->setEnabled(enabled);
    }
    if (triggerStatsLabel != nullptr)
    {
        triggerStatsLabel->setAlpha(enabled ? 1.0f : 0.5f);
    }
}

bool LfpLatencyRightMiddlePanel::isTriggerThresholdDragging() const
{
    return triggerThresholdSlider != nullptr && triggerThresholdSlider->isMouseButtonDown();
}

void LfpLatencyRightMiddlePanel::setAutoCalibrateOnStart(bool enabled, juce::NotificationType notification)
{
    if (autoCalOnStartToggle != nullptr)
    {
        autoCalOnStartToggle->setToggleState(enabled, notification);
    }
}

void LfpLatencyRightMiddlePanel::setTriggerCalibrationStatus(const TriggerCalibrationSnapshot &snap, bool isDigitalTtl)
{
    if (sampleNoiseButton == nullptr || triggerStatsLabel == nullptr)
    {
        return;
    }

    if (isDigitalTtl)
    {
        sampleNoiseButton->setButtonText("Sample Noise");
        sampleNoiseButton->setColour(TextButton::buttonColourId, juce::Colour(0xff3c4452));
        triggerStatsLabel->setColour(Label::textColourId, juce::Colour(0xff9ea7b8));
        triggerStatsLabel->setText("Digital TTL mode (no analog threshold)", juce::dontSendNotification);
        return;
    }

    if (snap.state == TriggerCalibrationState::SamplingNoise)
    {
        const int pct = std::clamp(static_cast<int>(std::lround(snap.progress * 100.0f)), 0, 100);
        sampleNoiseButton->setButtonText("Cancel (" + String(pct) + "%)");
        sampleNoiseButton->setColour(TextButton::buttonColourId, juce::Colour(0xff3d6fa5));
        triggerStatsLabel->setColour(Label::textColourId, juce::Colour(0xff7ec8ff));
        triggerStatsLabel->setText("Sampling noise... " + String(pct) + "% (triggers muted)", juce::dontSendNotification);
    }
    else if (snap.state == TriggerCalibrationState::Armed)
    {
        sampleNoiseButton->setButtonText("Cancel Arm");
        sampleNoiseButton->setColour(TextButton::buttonColourId, juce::Colour(0xff4f5d75));
        triggerStatsLabel->setColour(Label::textColourId, juce::Colour(0xfff2c94c));
        triggerStatsLabel->setText("Armed: will sample noise on start", juce::dontSendNotification);
    }
    else
    {
        sampleNoiseButton->setButtonText("Sample Noise");
        sampleNoiseButton->setColour(TextButton::buttonColourId, juce::Colour(0xff3c4452));
        triggerStatsLabel->setColour(Label::textColourId, juce::Colour(0xff9ea7b8));
        triggerStatsLabel->setText("Noise: " + formatCompactAmplitude(snap.noisePeakAbs) +
                                       "  Peak: " + formatCompactAmplitude(snap.observedPeakAbs) +
                                       "  Max: " + formatCompactAmplitude(snap.suggestedMax),
                                   juce::dontSendNotification);
    }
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
