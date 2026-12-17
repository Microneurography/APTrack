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

#pragma once

#include <EditorHeaders.h>
#include <functional>
#include <memory>

class LfpLatencyStimulusPanel : public Component,
                                public Slider::Listener,
                                public Button::Listener,
                                public Label::Listener
{
public:
    static constexpr float kAbsoluteMinVoltage = 0.0f;
    static constexpr float kAbsoluteMaxVoltage = 10.0f;
    static constexpr float kHighVoltageCap = 4.0f;

    LfpLatencyStimulusPanel();
    ~LfpLatencyStimulusPanel() override;

    void paint(Graphics &g) override;
    void resized() override;

    void sliderValueChanged(Slider *slider) override;
    void sliderDragEnded(Slider *slider) override;
    void buttonClicked(Button *button) override;
    void labelTextChanged(Label *labelThatHasChanged) override;

    int getPreferredHeight() const;

    void setVoltageState(float currentV, float minV, float maxV, bool allowUnlockIfAboveCap = false);
    void setTrackingRates(float increaseRate, float decreaseRate, bool allowAutoUnlink = false);
    void setTrackingActive(bool isTracking);

    float getCurrentVoltage() const { return currentVoltage; }
    float getMinVoltage() const { return minVoltage; }
    float getMaxVoltage() const { return maxVoltage; }
    float getIncreaseRate() const { return increaseRate; }
    float getDecreaseRate() const { return decreaseRate; }
    bool isTrackStepLinked() const { return trackRatesLinked; }

    // Callbacks into parent visualizer content component
    std::function<void(float currentV, float minV, float maxV)> onVoltageChanged;
    std::function<void(float increaseRate, float decreaseRate)> onTrackingRatesChanged;
    std::function<void()> onInteractionFinished;
    std::function<void()> onPreferredHeightChanged;

private:
    class VoltageGaugeSlider;

    void applyVoltageChange(float newCurrent, float newMin, float newMax, bool commitSave);
    void updateVoltageDisplays();
    void updateCapButtonAppearance();
    void updateLinkButtonAppearance();
    void updateTrackSliderVisibility();
    float getEffectiveMaxVoltage() const;

    float currentVoltage = 0.0f;
    float minVoltage = 0.5f;
    float maxVoltage = 10.0f;
    float increaseRate = 0.01f;
    float decreaseRate = 0.01f;

    bool voltageCapLocked = true;
    bool trackRatesLinked = true;
    bool trackingActive = false;

    std::unique_ptr<TextButton> capToggleButton;
    std::unique_ptr<TextButton> zeroVoltageButton;

    std::unique_ptr<Label> currentVoltageLabel;
    std::unique_ptr<TextButton> nudgeDownButton;
    std::unique_ptr<TextButton> nudgeUpButton;

    std::unique_ptr<VoltageGaugeSlider> voltageGauge;

    std::unique_ptr<Label> minCaptionLabel;
    std::unique_ptr<Label> minVoltageLabel;
    std::unique_ptr<Label> maxCaptionLabel;
    std::unique_ptr<Label> maxVoltageLabel;

    std::unique_ptr<TextButton> linkRatesButton;

    std::unique_ptr<Label> linkedRateLabel;
    std::unique_ptr<Slider> linkedRateSlider;

    std::unique_ptr<Label> increaseRateLabel;
    std::unique_ptr<Slider> increaseRateSlider;

    std::unique_ptr<Label> decreaseRateLabel;
    std::unique_ptr<Slider> decreaseRateSlider;

    Rectangle<int> headerTitleBounds;
    Rectangle<int> modeBadgeBounds;
    Rectangle<int> trackHeaderBounds;
    int trackDividerY = 0;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR(LfpLatencyStimulusPanel)
};
