// LfpLatencySpectrogramControlPanel.h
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

#ifndef LFPLATENCYSPECTROGRAMCONTROLPANEL_H
#define LFPLATENCYSPECTROGRAMCONTROLPANEL_H

#include <EditorHeaders.h>
#include <functional>
#include <memory>
#include "LfpLatencyProcessorVisualizerContentComponent.h"
#include "LfpLatencyElements.h"

class LfpLatencyProcessorVisualizerContentComponent;
class LfpLatencyLabelHorizontalSlider;

class LfpLatencySpectrogramControlPanel : public Component,
                                          public Slider::Listener,
                                          public TextEditor::Listener,
                                          public ComboBox::Listener
{
public:
    LfpLatencySpectrogramControlPanel(LfpLatencyProcessorVisualizerContentComponent *content);
    ~LfpLatencySpectrogramControlPanel() override;

    void paint(Graphics &g) override;
    void paintOverChildren(Graphics &g) override;
    void resized() override;

    bool isCollapsed() const;
    void setCollapsed(bool shouldCollapse, bool notify = true);
    int getPreferredHeight() const;

    void sliderValueChanged(Slider *sliderThatWasMoved) override;
    void sliderDragStarted(Slider *slider) override;
    void sliderDragEnded(Slider *slider) override;

    void textEditorTextChanged(TextEditor &editor) override;
    void textEditorReturnKeyPressed(TextEditor &editor) override;
    void textEditorEscapeKeyPressed(TextEditor &editor) override;
    void textEditorFocusLost(TextEditor &editor) override;

    void comboBoxChanged(ComboBox *comboBoxThatHasChanged) override;

    void setSampleRate(double sampleRateHz);

    void setImageThresholdRange(double newMinimum, double newMaximum, double newInterval = 0);
    void setSelectedScalePreset(double maxRangeUv, juce::NotificationType notification = juce::dontSendNotification);
    void setHighImageThresholdText(const String &newText);
    void setDetectionThresholdText(const String &newText);
    void setLowImageThresholdText(const String &newText);

    void setStartingSampleValue(double newValue, juce::NotificationType notification = juce::dontSendNotification);
    void setSubsamplesPerWindowValue(double newValue, juce::NotificationType notification = juce::dontSendNotification);
    double getSubsamplesPerWindowValue() const;
    double getSubsamplesPerWindowMaximum() const;
    double getSubsamplesPerWindowMinimum() const;
    void changeSubsamplesPerWindowValue(double deltaValue);
    double getStartingSampleValue() const;
    double getStartingSampleMaximum() const;
    double getStartingSampleMinimum() const;
    void changeStartingSampleValue(double deltaValue);
    double getImageThresholdMaxValue() const;
    void setImageThresholdMaxValue(double newValue, juce::NotificationType notification = juce::dontSendNotification);
    void changeImageThresholdMaxValue(double deltaValue);
    double getImageThresholdMinValue() const;
    void setImageThresholdMinValue(double newValue, juce::NotificationType notification = juce::dontSendNotification);
    void changeImageThresholdMinValue(double deltaValue);
    double getImageThresholdMaximum() const;
    double getImageThresholdMinimum() const;
    void setDetectionThresholdValue(double newValue, juce::NotificationType notification = juce::dontSendNotification);
    void setSearchBoxWidthValue(double newValue, juce::NotificationType notification = juce::dontSendNotification);

    std::function<void(int startingSample)> onStartingSampleChanged;
    std::function<void(int subsamplesPerWindow)> onSubsamplesPerWindowChanged;
    std::function<void(int searchBoxWidth)> onSearchBoxWidthChanged;
    std::function<void(float low, float det, float high)> onThresholdsEdited;
    std::function<void(double maxRangeUv)> onScalePresetChanged;
    std::function<void()> onInteractionFinished;
    std::function<void(bool collapsed)> onCollapsedChanged;

private:
    static int getMaxStartingSample();
    static int getMaxSubsamplesPerWindow();
    static constexpr int kMinSearchBoxWidthSamples = 1;
    static constexpr int kMaxSearchBoxWidthSamples = 1000;
    static constexpr int kHeaderHeight = 18;
    static constexpr int kCollapsedHeight = 24;
    static constexpr int kExpandedHeight = 128;

    double startingSampleToMs(int samples) const;
    int msToStartingSample(double ms) const;
    double subsamplesToMs(int spw) const;
    int msToSubsamples(double ms) const;
    double searchBoxWidthToMs(int halfSamples) const;
    int msToSearchBoxWidth(double ms) const;

    void updateTimeSliderRanges(juce::NotificationType notification);
    void syncThresholdEditsFromSlider(bool forceUpdate = false);
    void syncRangeComboBoxFromSlider();
    void commitThresholdEdit(TextEditor &editor);
    void updateChildVisibility();
    static String stripUvSuffix(const String &text);

    double sampleRateHz = 30000.0;
    int cachedStartingSample = 0;
    int cachedSubsamplesPerWindow = 60;
    int cachedSearchBoxWidth = 3;

    bool collapsed = false;
    bool isUpdatingThresholdEdits = false;
    bool suppressInteractionFinished = false;
    Slider *activeDragSlider = nullptr;
    TextEditor *dirtyThresholdEditor = nullptr;

    Rectangle<int> leftCardBounds;
    Rectangle<int> rightCardBounds;

    std::unique_ptr<TextButton> collapseToggleButton;

    std::unique_ptr<Label> startingSampleLabel;
    std::unique_ptr<Slider> startingSampleSlider;
    std::unique_ptr<Label> subsamplesPerWindowLabel;
    std::unique_ptr<Slider> subsamplesPerWindowSlider;
    std::unique_ptr<Label> searchBoxWidthLabel;
    std::unique_ptr<Slider> searchBoxWidthSlider;

    std::unique_ptr<Label> lowHeaderLabel;
    std::unique_ptr<Label> detHeaderLabel;
    std::unique_ptr<Label> highHeaderLabel;
    std::unique_ptr<Label> rangeHeaderLabel;

    std::unique_ptr<TextEditor> lowEdit;
    std::unique_ptr<TextEditor> detEdit;
    std::unique_ptr<TextEditor> highEdit;
    std::unique_ptr<ComboBox> rangeComboBox;

    std::unique_ptr<LfpLatencyLabelHorizontalSlider> imageThreshold;
};

#endif
