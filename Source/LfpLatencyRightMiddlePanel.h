// LfpLatencyRightMiddlePanel.h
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

#ifndef LFPLATENCYRIGHTMIDDLEPANEL_H
#define LFPLATENCYRIGHTMIDDLEPANEL_H

#include <EditorHeaders.h>
#include <functional>
#include <memory>
#include "LfpLatencyElements.h"
#include "LfpLatencyProcessorVisualizerContentComponent.h"

class LfpLatencyLabelTextEditor;
class LfpLatencyProcessorVisualizerContentComponent;

class LfpLatencyRightMiddlePanel : public Component,
                                   public Slider::Listener,
                                   public Button::Listener
{
public:
    LfpLatencyRightMiddlePanel(LfpLatencyProcessorVisualizerContentComponent *content);
    ~LfpLatencyRightMiddlePanel() override;

    void resized() override;
    void sliderValueChanged(Slider *slider) override;
    void buttonClicked(Button *button) override;

    /* Just pass in the value string, " ms" will be auto added. */
    void setROISpikeLatencyText(const String &newText);

    /* Just pass in the value string, " uV" will be auto added. */
    void setROISpikeMagnitudeText(const String &newText);

    double getTriggerThresholdValue() const;
    void setTriggerThresholdValue(double val, juce::NotificationType notification = juce::dontSendNotification);
    void setTriggerThresholdRange(double minVal, double maxVal);
    void setTriggerThresholdEnabled(bool enabled);
    bool isTriggerThresholdDragging() const;

    void setAutoCalibrateOnStart(bool enabled, juce::NotificationType notification = juce::dontSendNotification);
    void setTriggerCalibrationStatus(const TriggerCalibrationSnapshot &snap, bool isDigitalTtl);

    float getRefractoryMsValue() const;
    void setRefractoryMsValue(float ms, juce::NotificationType notification = juce::dontSendNotification);

    float getArtifactBlankingMsValue() const;
    void setArtifactBlankingMsValue(float ms, juce::NotificationType notification = juce::dontSendNotification);

    std::function<void(float)> onTriggerThresholdChanged;
    std::function<void()> onSampleNoiseClicked;
    std::function<void(bool)> onAutoCalibrateOnStartChanged;
    std::function<void(float)> onRefractoryMsChanged;
    std::function<void(float)> onArtifactBlankingMsChanged;

private:
    ScopedPointer<LfpLatencyLabelTextEditor> ROISpikeLatency;
    ScopedPointer<LfpLatencyLabelTextEditor> ROISpikeMagnitude;

    std::unique_ptr<Label> triggerThresholdLabel;
    std::unique_ptr<Slider> triggerThresholdSlider;
    std::unique_ptr<TextButton> sampleNoiseButton;
    std::unique_ptr<ToggleButton> autoCalOnStartToggle;
    std::unique_ptr<Label> triggerStatsLabel;

    std::unique_ptr<Label> refractoryLabel;
    std::unique_ptr<Slider> refractorySlider;

    std::unique_ptr<Label> blankingLabel;
    std::unique_ptr<Slider> blankingSlider;
};

#endif
