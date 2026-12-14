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
#ifndef __JUCE_HEADER_D83F67960ECDED8C__
#define __JUCE_HEADER_D83F67960ECDED8C__

#include <EditorHeaders.h>
#include <algorithm>
#include <memory>
#include <string>
#include <unordered_map>
#include "LfpLatencyProcessor.h"
#include "pulsePalController/ppControllerVisualizer.h"

#include "LfpLatencySpectrogram.h"
#include "LfpLatencySpectrogramPanel.h"
#include "LfpLatencySpectrogramControlPanel.h"
#include "LfpLatencyOtherControlPanel.h"
#include "LfpLatencyRightMiddlePanel.h"
#include "LfpLatencyWaveformPanel.h"
#include "SpikeGroupTableContent.h"

class LfpLatencySpectrogramControlPanel;
class LfpLatencyOtherControlPanel;
class LfpLatencyRightMiddlePanel;
class SpikeGroupTableContent;
class LfpLatencySpectrogramPanel;
class LfpLatencyProcessorVisualizerContentComponent : public Component,
                                                      public Slider::Listener,
                                                      public Button::Listener

{
public:
    LfpLatencyProcessorVisualizerContentComponent(LfpLatencyProcessor *processor);
    ~LfpLatencyProcessorVisualizerContentComponent();

    void paint(Graphics &g) override;
    void resized() override;
    void sliderValueChanged(Slider *sliderThatWasMoved) override;
    void sliderDragEnded(Slider *sliderThatWasMoved) override;
    void buttonClicked(Button *buttonThatWasClicked) override;
    bool keyPressed(const KeyPress &k) override;
    void mouseWheelMove(const MouseEvent &e, const MouseWheelDetails &wheel) override;

    int getSearchBoxSampleLocation() const;
    void setSearchBoxSampleLocation(int x);
    int getSearchBoxWidth() const;
    double getSampleRate() const;
    void setSampleRate(double sr);
    void exportSpikeHistoryToCsv();

    int getStartingSample() const;
    bool getExtendedColorScale() const;
    int getSubsamplesPerWindow() const;
    float getLowImageThreshold() const;
    float getHighImageThreshold() const;
    float getDetectionThreshold() const;
    int getColorStyleComboBoxSelectedId() const;
    void tryToSave();
    void syncFromProcessorState();
    void updateTriggerControlStates();
    void updateTriggerSummary();

    std::tuple<float, float, float, float, Colour> getSearchBoxInfo() const;

private:
    friend class LfpLatencyProcessorVisualizer;
    friend class TableContent;
    friend class LfpLatencySpectrogramControlPanel;

    LfpLatencyProcessor *processor = nullptr;
    ScopedPointer<SpikeGroupTableContent> spikeTrackerContent;
    ScopedPointer<LfpLatencySpectrogramControlPanel> spectrogramControlPanel;
    ScopedPointer<LfpLatencyOtherControlPanel> otherControlPanel;
    ScopedPointer<LfpLatencySpectrogramPanel> spectrogramPanel;
    ScopedPointer<LfpLatencyRightMiddlePanel> rightMiddlePanel;

    // Image thresholds
    float lowImageThreshold = 5.0f;
    float highImageThreshold = 80.0f;
    int colorStyle = 1;

    // SearchBoxParams
    int searchBoxLocation = 150;
    int searchBoxWidth = 100;

    bool extendedColorScale = false;
    float detectionThreshold = 20.0f;
    int subsamplesPerWindow = 60;
    int startingSample = 0;

    double currentSampleRate = 30000.0;
    float conductionDistance = 100.0f;
    int stimuli = 4;

    static constexpr float kHighVoltageWarningThreshold = 4.0f;
    float stimulusVoltage = 0.0f;
    float stimulusVoltageMax = 10.0f;
    float stimulusVoltageMin = 0.5f;
    float lastApprovedStimulusVoltage = 0.0f;
    bool voltageTooHighOkay = false;

    float trackSpike_DecreaseRate = 0.01f;
    float trackSpike_IncreaseRate = 0.01f;

    bool isSaving = false;
    std::unordered_map<std::string, juce::String> valuesMap;

    // setup
    ScopedPointer<Label> trackSpike_IncreaseRate_Slider_Label;
    ScopedPointer<Slider> trackSpike_IncreaseRate_Slider;
    ScopedPointer<TextEditor> trackSpike_IncreaseRate_Text;

    ScopedPointer<Label> trackSpike_DecreaseRate_Slider_Label;
    ScopedPointer<Slider> trackSpike_DecreaseRate_Slider;
    ScopedPointer<TextEditor> trackSpike_DecreaseRate_Text;

    ScopedPointer<Slider> stimulusVoltageSlider;
    ScopedPointer<Label> stimulusVoltageSliderLabel;

    ScopedPointer<TextEditor> stimulusVoltageMax_text;
    ScopedPointer<Label> stimulusVoltageMax_textLabel;

    ScopedPointer<TextEditor> stimulusVoltage_text;
    ScopedPointer<Label> stimulusVoltage_textLabel;

    ScopedPointer<TextEditor> stimulusVoltageMin_text;
    ScopedPointer<Label> stimulusVoltageMin_textLabel;

    // main GUI
    ScopedPointer<ComboBox> colorStyleComboBox;
    ScopedPointer<Label> colorStyleComboBoxLabel;

    ScopedPointer<ToggleButton> extendedColorScaleToggleButton;
    ScopedPointer<Label> extendedColorScaleToggleButtonLabel;

    // Stimulus control
    ScopedPointer<ppControllerVisualizer> ppControllerComponent;

    ScopedPointer<ComboBox> triggerModeComboBox;
    ScopedPointer<Label> triggerModeComboBoxLabel;

    ScopedPointer<ComboBox> ttlLineComboBox;
    ScopedPointer<Label> ttlLineComboBoxLabel;

    ScopedPointer<ComboBox> triggerChannelComboBox;
    ScopedPointer<Label> triggerChannelComboBoxLabel;

    ScopedPointer<ComboBox> dataChannelComboBox;
    ScopedPointer<Label> dataChannelComboBoxLabel;

    ScopedPointer<Slider> Trigger_threshold;

    ScopedPointer<TableListBox> spikeTracker;
    ScopedPointer<TextButton> addNewSpikeButton;
    std::unique_ptr<TextButton> exportCsvButton;

    ScopedPointer<Slider> stimuliNumberSlider;
    ScopedPointer<TextEditor> stimuliNumber;
    ScopedPointer<Label> stimuliNumberLabel;

    SpikeGroupTableContent tcon;

    std::unique_ptr<Component> createSetupView();
    std::unique_ptr<Component> stimulusSettingsView;
    std::unique_ptr<LfpLatencyWaveformPanel> waveformPanel;
    std::unique_ptr<LookAndFeel> apTrackLookAndFeel;
    juce::Component::SafePointer<juce::CallOutBox> activeCallOutBox;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR(LfpLatencyProcessorVisualizerContentComponent)
};

#endif // __JUCE_HEADER_D83F67960ECDED8C__
