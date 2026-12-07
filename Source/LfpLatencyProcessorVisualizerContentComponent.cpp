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
#include "LfpLatencyProcessorVisualizerContentComponent.h"
#include <cmath>
#include <exception>

// So we can make the setup box less dark.
class APTrackLookAndFeel : public juce::LookAndFeel_V3
{
public:
    void drawCallOutBoxBackground(CallOutBox &box, Graphics &g, const Path &path, Image &cachedImage) override
    {
        if (cachedImage.isNull())
        {
            cachedImage = Image(Image::ARGB, box.getWidth(), box.getHeight(), true);
            Graphics g2(cachedImage);

            DropShadow(Colours::darkgrey.withAlpha(1.0f), 8, juce::Point<int>(0, 2)).drawForPath(g2, path);
        }

        g.setColour(Colours::black);
        g.drawImageAt(cachedImage, 0, 0);

        g.setColour(juce::Colour::greyLevel(0.23f).withAlpha(0.9f));
        g.fillPath(path);

        g.setColour(Colours::white.withAlpha(0.8f));
        g.strokePath(path, PathStrokeType(2.0f));
    }

    void drawLinearSliderBackground(Graphics &g, int x, int y, int width, int height,
                                    float /*sliderPos*/,
                                    float /*minSliderPos*/,
                                    float /*maxSliderPos*/,
                                    const Slider::SliderStyle /*style*/, Slider &slider) override
    {
        const float sliderRadius = (float)(getSliderThumbRadius(slider) - 2);

        const Colour trackColour(slider.findColour(Slider::trackColourId));
        const Colour gradCol1(trackColour.overlaidWith(Colours::lightgrey.withAlpha(slider.isEnabled() ? 0.25f : 0.13f)));
        const Colour gradCol2(trackColour.overlaidWith(Colour(0x14000000)));
        Path indent;

        if (slider.isHorizontal())
        {
            const float iy = y + height * 0.5f - sliderRadius * 0.5f;
            const float ih = sliderRadius;

            g.setGradientFill(ColourGradient(gradCol1, 0.0f, iy,
                                             gradCol2, 0.0f, iy + ih, false));

            indent.addRoundedRectangle(x - sliderRadius * 0.5f, iy,
                                       width + sliderRadius, ih,
                                       5.0f);
        }
        else
        {
            const float ix = x + width * 0.5f - sliderRadius * 0.5f;
            const float iw = sliderRadius;

            g.setGradientFill(ColourGradient(gradCol1, ix, 0.0f,
                                             gradCol2, ix + iw, 0.0f, false));

            indent.addRoundedRectangle(ix, y - sliderRadius * 0.5f,
                                       iw, height + sliderRadius,
                                       5.0f);
        }

        g.fillPath(indent);

        g.setColour(Colour(0x4c000000));
        g.strokePath(indent, PathStrokeType(0.5f));
    }
};

//==============================================================================
LfpLatencyProcessorVisualizerContentComponent::LfpLatencyProcessorVisualizerContentComponent(LfpLatencyProcessor *processor)
    : processor(processor),
      colorStyle(1),
      searchBoxLocation(150),
      subsamplesPerWindow(60),
      startingSample(0),
      tcon(processor)
{
    apTrackLookAndFeel = std::make_unique<APTrackLookAndFeel>();

    searchBoxWidth = 100;
    conductionDistance = 100.0f;

    setWantsKeyboardFocus(true);

    stimulusVoltage = 0.0f;
    stimulusVoltageMax = 10.0f;
    stimulusVoltageMin = 0.5f;
    lastApprovedStimulusVoltage = 0.0f;
    voltageTooHighOkay = false;

    lowImageThreshold = 5.0f;
    highImageThreshold = 80.0f;
    detectionThreshold = 20.0f;

    trackSpike_IncreaseRate = 0.01f;
    trackSpike_DecreaseRate = 0.01f;

    LfpLatencyProcessor::loadRecoveryData(&valuesMap);

    auto tryParseFloat = [&](const std::string &key, float &dest, float minVal, float maxVal)
    {
        auto it = valuesMap.find(key);
        if (it == valuesMap.end())
            return;
        try
        {
            const float parsed = std::stof(it->second.toStdString());
            if (std::isfinite(parsed))
                dest = std::clamp(parsed, minVal, maxVal);
        }
        catch (const std::exception &)
        {
        }
    };
    auto tryParseInt = [&](const std::string &key, int &dest, int minVal, int maxVal)
    {
        auto it = valuesMap.find(key);
        if (it == valuesMap.end())
            return;
        try
        {
            const int parsed = std::stoi(it->second.toStdString());
            dest = std::clamp(parsed, minVal, maxVal);
        }
        catch (const std::exception &)
        {
        }
    };

    tryParseFloat("trackSpike_IncreaseRate", trackSpike_IncreaseRate, 0.0f, 0.1f);
    tryParseFloat("trackSpike_DecreaseRate", trackSpike_DecreaseRate, 0.0f, 0.1f);
    tryParseFloat("stimulusVoltageMax", stimulusVoltageMax, 0.0f, 10.0f);
    tryParseFloat("stimulusVoltageMin", stimulusVoltageMin, 0.0f, 10.0f);
    if (stimulusVoltageMin > stimulusVoltageMax)
    {
        stimulusVoltageMin = stimulusVoltageMax;
    }
    tryParseFloat("stimulusVoltage", stimulusVoltage, stimulusVoltageMin, std::min(stimulusVoltageMax, kHighVoltageWarningThreshold));
    lastApprovedStimulusVoltage = stimulusVoltage;

    tryParseFloat("highImageThreshold", highImageThreshold, 0.0f, 100.0f);
    tryParseFloat("lowImageThreshold", lowImageThreshold, 0.0f, 100.0f);
    if (lowImageThreshold > highImageThreshold)
    {
        lowImageThreshold = highImageThreshold;
    }
    tryParseFloat("detectionThreshold", detectionThreshold, lowImageThreshold, highImageThreshold);

    const int maxSubsample = std::max(1, static_cast<int>(std::round(DATA_CACHE_SIZE_SAMPLES / SPECTROGRAM_HEIGHT)));
    tryParseInt("searchBoxLocation", searchBoxLocation, 0, SPECTROGRAM_HEIGHT);
    tryParseInt("searchBoxWidth", searchBoxWidth, 1, 1000);
    tryParseInt("subsamplesPerWindow", subsamplesPerWindow, 1, maxSubsample);
    tryParseInt("startingSample", startingSample, 0, DATA_CACHE_SIZE_SAMPLES - 1);

    if (valuesMap.find("extendedColorScale") != valuesMap.end())
    {
        extendedColorScale = (valuesMap["extendedColorScale"] == "1");
    }
    else
    {
        extendedColorScale = false;
    }

    if (processor != nullptr)
    {
        processor->setTrackingIncreaseRate(trackSpike_IncreaseRate);
        processor->setTrackingDecreaseRate(trackSpike_DecreaseRate);
        if (processor->pulsePalController)
        {
            processor->pulsePalController->setMaxStimulusVoltage(stimulusVoltageMax);
            processor->pulsePalController->setMinStimulusVoltage(stimulusVoltageMin);
            processor->pulsePalController->setStimulusVoltage(stimulusVoltage);
        }
    }

    addAndMakeVisible(ppControllerComponent = new ppControllerVisualizer(processor));

    // OPTIONS BUTTON-------------------------------------------------------------------------------------------------------------------------------------------------------------------------------

    colorStyleComboBox = new ComboBox("Color style selector");
    colorStyleComboBox->setEditableText(false);
    colorStyleComboBox->setJustificationType(Justification::centredLeft);
    colorStyleComboBox->setTextWhenNothingSelected(TRANS("WHOT"));
    colorStyleComboBox->addItem("WHOT", 1);
    colorStyleComboBox->addItem("BHOT", 2);
    colorStyleComboBox->addItem("WHOT,PLAIN", 3);
    colorStyleComboBox->addItem("BHOT,PLAIN", 4);
    colorStyleComboBox->addItem("Lines", 5);
    colorStyleComboBoxLabel = new Label("Color_Style_Combo_Box_Label");
    colorStyleComboBoxLabel->setText("Color Style Combination", dontSendNotification);

    extendedColorScaleToggleButton = new ToggleButton("");
    extendedColorScaleToggleButton->addListener(this);
    extendedColorScaleToggleButton->setColour(ToggleButton::ColourIds::tickDisabledColourId, Colours::lightgrey);
    extendedColorScaleToggleButtonLabel = new Label("Extended_Scale_Toggle_Button_Label");
    extendedColorScaleToggleButtonLabel->setText("Extended Scale", dontSendNotification);

    triggerChannelComboBox = new ComboBox("Trigger Channel");
    triggerChannelComboBox->setEditableText(false);
    triggerChannelComboBox->setJustificationType(Justification::centredLeft);
    triggerChannelComboBox->setTextWhenNothingSelected(TRANS("None"));
    triggerChannelComboBox->addSectionHeading("Trigger");
    triggerChannelComboBoxLabel = new Label("Trigger_Channel_Combo_Box_Label");
    triggerChannelComboBoxLabel->setText("Trigger Channel", dontSendNotification);

    dataChannelComboBox = new ComboBox("Data Channel");
    dataChannelComboBox->setEditableText(false);
    dataChannelComboBox->setJustificationType(Justification::centredLeft);
    dataChannelComboBox->setTextWhenNothingSelected(TRANS("None"));
    dataChannelComboBox->addSectionHeading("Data");
    dataChannelComboBoxLabel = new Label("Data_Channel_Combo_Box_Label");
    dataChannelComboBoxLabel->setText("Data Channel", dontSendNotification);

    stimuliNumberSlider = new Slider("stimuliNumberSlider");
    stimuliNumberSlider->setRange(1, 10, 1);
    stimuliNumberSlider->setSliderStyle(Slider::Rotary);
    stimuliNumberSlider->setTextBoxStyle(Slider::NoTextBox, false, 80, 20);
    stimuliNumberSlider->addListener(this);
    stimuliNumberSlider->setValue(stimuli, juce::dontSendNotification);
    stimuliNumber = new TextEditor("Number of Stimuli");
    stimuliNumber->setText(String(stimuli), dontSendNotification);
    stimuliNumberLabel = new Label("Stimuli_Number_Label");
    stimuliNumberLabel->setText("Stimuli Number", dontSendNotification);

    // SETUP BUTTON -------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------
    trackSpike_IncreaseRate_Slider = new Slider("trackSpike_IncreaseRate_Slider");
    trackSpike_IncreaseRate_Slider->setRange(0.0f, 0.1f, 0.01f);
    trackSpike_IncreaseRate_Slider->setSliderStyle(Slider::Rotary);
    trackSpike_IncreaseRate_Slider->setTextBoxStyle(Slider::NoTextBox, false, 80, 20);
    trackSpike_IncreaseRate_Slider->addListener(this);
    trackSpike_IncreaseRate_Slider->setValue(trackSpike_IncreaseRate, juce::dontSendNotification);
    trackSpike_IncreaseRate_Slider_Label = new Label("Track_Spike_Increase_Rate_Slider_Label");
    trackSpike_IncreaseRate_Slider_Label->setText("Increase Rate of Spike Tracking", dontSendNotification);
    trackSpike_IncreaseRate_Slider_Label->setColour(Label::ColourIds::textColourId, Colours::white);

    trackSpike_DecreaseRate_Slider = new Slider("trackSpike_DecreaseRate_Slider");
    trackSpike_DecreaseRate_Slider->setRange(0.0f, 0.1f, 0.01f);
    trackSpike_DecreaseRate_Slider->setSliderStyle(Slider::Rotary);
    trackSpike_DecreaseRate_Slider->setTextBoxStyle(Slider::NoTextBox, false, 80, 20);
    trackSpike_DecreaseRate_Slider->addListener(this);
    trackSpike_DecreaseRate_Slider->setValue(trackSpike_DecreaseRate, juce::dontSendNotification);
    trackSpike_DecreaseRate_Slider_Label = new Label("Track_Spike_Decrease_Rate_Slider_Label");
    trackSpike_DecreaseRate_Slider_Label->setText("Decrease Rate of Spike Tracking", dontSendNotification);
    trackSpike_DecreaseRate_Slider_Label->setColour(Label::ColourIds::textColourId, Colours::white);

    trackSpike_IncreaseRate_Text = new TextEditor("trackSpike_IncreaseRate_Text");
    trackSpike_IncreaseRate_Text->setText("+" + String(trackSpike_IncreaseRate_Slider->getValue(), 2) + " V", dontSendNotification);

    trackSpike_DecreaseRate_Text = new TextEditor("trackSpike_DecreaseRate_Text");
    trackSpike_DecreaseRate_Text->setText("-" + String(trackSpike_DecreaseRate_Slider->getValue(), 2) + " V", dontSendNotification);

    stimulusVoltageSlider = new Slider("stimulusVoltage");
    stimulusVoltageSlider->setRange(0.0f, 10.0f, 0);
    stimulusVoltageSlider->setSliderStyle(Slider::ThreeValueVertical);
    stimulusVoltageSlider->setTextBoxStyle(Slider::NoTextBox, true, 80, 20);
    stimulusVoltageSlider->addListener(this);
    stimulusVoltageSlider->setLookAndFeel(apTrackLookAndFeel.get());
    stimulusVoltageSlider->setColour(Slider::ColourIds::thumbColourId, Colours::darkgrey);
    stimulusVoltageSliderLabel = new Label("Stimulus_Voltage_Slider_Label");
    stimulusVoltageSliderLabel->setText("Stimulus Voltage", dontSendNotification);
    stimulusVoltageSliderLabel->setColour(Label::ColourIds::textColourId, Colours::white);

    stimulusVoltageMin_text = new TextEditor("Stimulus Min");
    stimulusVoltageMin_text->setText(String(stimulusVoltageMin, 2) + " V", dontSendNotification);
    stimulusVoltageMin_textLabel = new Label("Stimulus_Voltage_Min_Text_Label");
    stimulusVoltageMin_textLabel->setText("Stimulus Voltage Min", dontSendNotification);
    stimulusVoltageMin_textLabel->setColour(Label::ColourIds::textColourId, Colours::white);

    stimulusVoltageMax_text = new TextEditor("Stimulus Max");
    stimulusVoltageMax_text->setText(String(stimulusVoltageMax, 2) + " V", dontSendNotification);
    stimulusVoltageMax_textLabel = new Label("Stimulus_Voltage_Max_Text_Label");
    stimulusVoltageMax_textLabel->setText("Stimulus Voltage Max", dontSendNotification);
    stimulusVoltageMax_textLabel->setColour(Label::ColourIds::textColourId, Colours::white);

    stimulusVoltage_text = new TextEditor("Stimulus now");
    stimulusVoltage_text->setText(String(stimulusVoltage, 2) + " V", dontSendNotification);
    stimulusVoltage_textLabel = new Label("Stimulus_Voltage_Text_Label");
    stimulusVoltage_textLabel->setText("Current Stimulus Voltage", dontSendNotification);
    stimulusVoltage_textLabel->setColour(Label::ColourIds::textColourId, Colours::white);

    // MULTI SPIKE AND THRESHOLD TRACKING------------------------------------------------------------------------------------------------------------------------------------------------------------------------------

    addAndMakeVisible(spikeTracker = new juce::TableListBox("Tracked Spikes", &tcon));
    tcon.setOnTableChanged([this]()
                           {
                               if (spikeTracker != nullptr)
                               {
                                   spikeTracker->updateContent();
                               }
                           });
    spikeTracker->setColour(ListBox::backgroundColourId, Colours::lightgrey);
    spikeTracker->getHeader().addColumn("S", 1, 30);
    spikeTracker->getHeader().addColumn("Location", 2, 100);
    spikeTracker->getHeader().addColumn("%", 3, 30);
    spikeTracker->getHeader().addColumn("Detection Value", 4, 100);
    spikeTracker->getHeader().addColumn("Track Spike", 5, 30);
    spikeTracker->getHeader().addColumn("Track Threshold", 6, 30);
    spikeTracker->getHeader().addColumn("Threshold", 8, 30);

    spikeTracker->getHeader().addColumn("Delete", 7, 30);
    spikeTracker->updateContent();

    addAndMakeVisible(addNewSpikeButton = new juce::TextButton("+"));
    addNewSpikeButton->addListener(this);

    addAndMakeVisible(cmLabel = new Label("cm_label"));
    cmLabel->setText("cm", dontSendNotification);

    addAndMakeVisible(textBox2 = new TextEditor("selectedDataChanText"));
    textBox2->setText("Data", dontSendNotification);

    addAndMakeVisible(textBox1 = new TextEditor("selectedTriggerChanText"));
    textBox1->setText("Trigger", dontSendNotification);

    stimulusSettingsView = createSetupView();
    addAndMakeVisible(stimulusSettingsView.get());

    colorStyleComboBox->setSelectedId(1, juce::dontSendNotification);

    spectrogramControlPanel = new LfpLatencySpectrogramControlPanel(this);
    addAndMakeVisible(spectrogramControlPanel);

    extendedColorScaleToggleButton->setToggleState(extendedColorScale, sendNotificationSync);

    otherControlPanel = new LfpLatencyOtherControlPanel(this);
    addAndMakeVisible(otherControlPanel);
    otherControlPanel->toBack();

    spectrogramPanel = new LfpLatencySpectrogramPanel(this);
    addAndMakeVisible(spectrogramPanel);
    spectrogramPanel->setSearchBoxValue(searchBoxLocation, juce::dontSendNotification);
    spectrogramControlPanel->setSearchBoxWidthValue(searchBoxWidth, juce::dontSendNotification);

    rightMiddlePanel = new LfpLatencyRightMiddlePanel(this);

    rightMiddlePanel->setROISpikeLatencyText(String(searchBoxLocation));
    rightMiddlePanel->setROISpikeMagnitudeText("NaN");

    setSize(700, 900);

    spikeDetected = false;
}

LfpLatencyProcessorVisualizerContentComponent::~LfpLatencyProcessorVisualizerContentComponent()
{
    if (activeCallOutBox != nullptr)
    {
        activeCallOutBox->setLookAndFeel(nullptr);
        activeCallOutBox->dismiss();
    }
    if (stimulusVoltageSlider != nullptr)
    {
        stimulusVoltageSlider->setLookAndFeel(nullptr);
    }

    tryToSave();

    colorStyleComboBox = nullptr;
    stimulusVoltageSlider = nullptr;

    textBox1 = nullptr;
    textBox2 = nullptr;

    triggerChannelComboBox = nullptr;
    dataChannelComboBox = nullptr;

    spikeTracker = nullptr;
    spikeTrackerContent = nullptr;

    trackSpike_IncreaseRate_Slider = nullptr;
    trackSpike_DecreaseRate_Slider = nullptr;

    trackSpike_IncreaseRate_Text = nullptr;
    trackSpike_DecreaseRate_Text = nullptr;

    stimuliNumber = nullptr;
    stimuliNumberLabel = nullptr;
    stimuliNumberSlider = nullptr;

    stimulusSettingsView.reset();
    apTrackLookAndFeel.reset();
}

//==============================================================================
void LfpLatencyProcessorVisualizerContentComponent::paint(Graphics &g)
{
    g.fillAll(Colours::grey);
    g.setOpacity(1.0f);
}

void LfpLatencyProcessorVisualizerContentComponent::resized()
{
    auto area = getLocalBounds();

    auto rightPane = area.removeFromRight(300);
    auto leftPane = area;

    auto leftTop = leftPane.withTrimmedBottom(static_cast<int>(0.2 * leftPane.getHeight()));
    auto leftBottom = leftPane.withTrimmedTop(static_cast<int>(0.8 * leftPane.getHeight()));

    spectrogramControlPanel->setBounds(leftTop.removeFromBottom(100));
    spectrogramPanel->setBounds(leftTop);

    // #TODO: rename otherControlPanel to SpikeTable
    otherControlPanel->setBounds(rightPane.removeFromTop(50));

    ppControllerComponent->setBounds(rightPane.removeFromTop(PPCONTROLLER_HEIGHT));

    stimulusSettingsView->setBounds(rightPane.removeFromTop(400));

    auto st_main = leftBottom.withTrimmedBottom(20);
    auto st_button = leftBottom.removeFromBottom(20).removeFromRight(20);
    spikeTracker->setBounds(st_main);
    addNewSpikeButton->setBounds(st_button);
}

bool LfpLatencyProcessorVisualizerContentComponent::keyPressed(const KeyPress &k)
{
    // Increase search box location
    if ((k == KeyPress::rightKey || k == KeyPress::numberPad6) && (searchBoxLocation < SPECTROGRAM_HEIGHT))
    {
        spectrogramPanel->changeSearchBoxValue(5);
        return true;
    }
    // Decrease search box location
    else if ((k == KeyPress::leftKey || k == KeyPress::numberPad4) && (searchBoxLocation > 0))
    {
        spectrogramPanel->changeSearchBoxValue(-5);
        return true;
    }

    auto subsamplesPerWindowValue = spectrogramControlPanel->getSubsamplesPerWindowValue();
    // Increase subsamplesperwindow
    if ((k.getTextCharacter() == '=' || k.getTextCharacter() == '+' || k == KeyPress::numberPadAdd) && (subsamplesPerWindowValue < spectrogramControlPanel->getSubsamplesPerWindowMaximum()))
    {
        spectrogramControlPanel->changeSubsamplesPerWindowValue(5);
        return true;
    }
    // Decrease subsamplesperwindow
    else if ((k.getTextCharacter() == '-' || k == KeyPress::numberPadSubtract) && (subsamplesPerWindowValue > spectrogramControlPanel->getSubsamplesPerWindowMinimum()))
    {
        spectrogramControlPanel->changeSubsamplesPerWindowValue(-5);
        return true;
    }

    auto startingSampleValue = spectrogramControlPanel->getStartingSampleValue();
    // Increase starting sample
    if ((k == KeyPress::upKey || k == KeyPress::numberPad8) && (startingSampleValue < spectrogramControlPanel->getStartingSampleMaximum()))
    {
        spectrogramControlPanel->changeStartingSampleValue(100);
        return true;
    }
    // Decrease starting sample
    else if ((k == KeyPress::downKey || k == KeyPress::numberPad2) && (startingSampleValue > spectrogramControlPanel->getStartingSampleMinimum()))
    {
        spectrogramControlPanel->changeStartingSampleValue(-100);
        return true;
    }

    auto highImageThresholdVal = spectrogramControlPanel->getImageThresholdMaxValue();
    auto lowImageThresholdVal = spectrogramControlPanel->getImageThresholdMinValue();
    // Increase highImageThreshold
    if ((k == KeyPress::pageUpKey || k == KeyPress::numberPad9) && (highImageThresholdVal < spectrogramControlPanel->getImageThresholdMaximum()))
    {
        spectrogramControlPanel->changeImageThresholdMaxValue(2);
        return true;
    }
    // Decrease highImageThreshold
    else if ((k == KeyPress::pageDownKey || k == KeyPress::numberPad3) && (highImageThresholdVal > spectrogramControlPanel->getImageThresholdMinimum()))
    {
        spectrogramControlPanel->changeImageThresholdMaxValue(-2);
        return true;
    }
    // Increase lowImageThreshold
    else if ((k == KeyPress::homeKey || k == KeyPress::numberPad7) && (lowImageThresholdVal < spectrogramControlPanel->getImageThresholdMaximum()))
    {
        spectrogramControlPanel->changeImageThresholdMinValue(2);
        return true;
    }
    // Decrease lowImageThreshold
    else if ((k == KeyPress::endKey || k == KeyPress::numberPad1) && (lowImageThresholdVal > spectrogramControlPanel->getImageThresholdMinimum()))
    {
        spectrogramControlPanel->changeImageThresholdMinValue(-2);
        return true;
    }

    return false;
}

int LfpLatencyProcessorVisualizerContentComponent::getSearchBoxSampleLocation()
{
    return (searchBoxLocation * subsamplesPerWindow) + startingSample;
}

void LfpLatencyProcessorVisualizerContentComponent::setSearchBoxSampleLocation(int x)
{
    const int spw = std::max(1, subsamplesPerWindow);
    int out = (x - startingSample) / spw;
    out = std::clamp(out, 0, spectrogramPanel->getImageHeight());
    spectrogramPanel->setSearchBoxValue(out, juce::dontSendNotification);
    searchBoxLocation = out;
}

void LfpLatencyProcessorVisualizerContentComponent::sliderValueChanged(Slider *sliderThatWasMoved)
{
    if (sliderThatWasMoved == stimulusVoltageSlider)
    {
        float newMin = static_cast<float>(std::clamp(sliderThatWasMoved->getMinValue(), 0.0, 10.0));
        float newMax = static_cast<float>(std::clamp(sliderThatWasMoved->getMaxValue(), 0.0, 10.0));
        if (newMin > newMax)
        {
            newMin = newMax;
        }

        stimulusVoltageMin = newMin;
        valuesMap["stimulusVoltageMin"] = String(stimulusVoltageMin, 2);
        stimulusVoltageMin_text->setText(String(stimulusVoltageMin, 2) + " V", juce::dontSendNotification);

        stimulusVoltageMax = newMax;
        valuesMap["stimulusVoltageMax"] = String(stimulusVoltageMax, 2);
        stimulusVoltageMax_text->setText(String(stimulusVoltageMax, 2) + " V", juce::dontSendNotification);

        const float requestedVoltage = std::clamp(static_cast<float>(sliderThatWasMoved->getValue()), stimulusVoltageMin, stimulusVoltageMax);

        if (requestedVoltage > kHighVoltageWarningThreshold && !voltageTooHighOkay)
        {
            const bool approved = AlertWindow::showOkCancelBox(
                AlertWindow::AlertIconType::WarningIcon,
                "Voltage Could Be Too High",
                "Are you sure you want to set the voltage above 4.0 V (" + String(requestedVoltage, 2) + " V)?",
                "Yes",
                "No");

            if (approved)
            {
                voltageTooHighOkay = true;
                stimulusVoltage = requestedVoltage;
                lastApprovedStimulusVoltage = stimulusVoltage;
            }
            else
            {
                stimulusVoltage = std::clamp(lastApprovedStimulusVoltage, stimulusVoltageMin, std::min(stimulusVoltageMax, kHighVoltageWarningThreshold));
                stimulusVoltageSlider->setValue(stimulusVoltage, juce::dontSendNotification);
            }
        }
        else
        {
            if (requestedVoltage <= kHighVoltageWarningThreshold)
            {
                voltageTooHighOkay = false;
            }
            stimulusVoltage = requestedVoltage;
            lastApprovedStimulusVoltage = stimulusVoltage;
        }

        valuesMap["stimulusVoltage"] = String(stimulusVoltage, 2);
        stimulusVoltage_text->setText(String(stimulusVoltage, 2) + " V", juce::dontSendNotification);

        if (processor != nullptr && processor->pulsePalController)
        {
            processor->pulsePalController->setMaxStimulusVoltage(stimulusVoltageMax);
            processor->pulsePalController->setMinStimulusVoltage(stimulusVoltageMin);
            processor->pulsePalController->setStimulusVoltage(stimulusVoltage);
        }
    }
    if (sliderThatWasMoved->getName() == "Image Threshold")
    {
        lowImageThreshold = static_cast<float>(sliderThatWasMoved->getMinValue());
        valuesMap["lowImageThreshold"] = String(lowImageThreshold, 1);
        spectrogramControlPanel->setLowImageThresholdText(String(lowImageThreshold, 1) + " uV");

        highImageThreshold = static_cast<float>(sliderThatWasMoved->getMaxValue());
        valuesMap["highImageThreshold"] = String(highImageThreshold, 1);
        spectrogramControlPanel->setHighImageThresholdText(String(highImageThreshold, 1) + " uV");

        detectionThreshold = static_cast<float>(sliderThatWasMoved->getValue());
        valuesMap["detectionThreshold"] = String(detectionThreshold, 1);
        spectrogramControlPanel->setDetectionThresholdText(String(detectionThreshold, 1) + " uV");

        if (processor != nullptr)
        {
            processor->setSelectedSpikeThreshold(detectionThreshold);
        }
        if (highImageThreshold == lowImageThreshold)
        {
            if (lowImageThreshold == 0)
            {
                highImageThreshold++;
                spectrogramControlPanel->setHighImageThresholdText(String(highImageThreshold, 1) + " uV");
            }
            else
            {
                lowImageThreshold--;
                spectrogramControlPanel->setLowImageThresholdText(String(lowImageThreshold, 1) + " uV");
            }
        }
    }
    if (sliderThatWasMoved->getName() == "Search Box")
    {
        searchBoxLocation = static_cast<int>(sliderThatWasMoved->getValue());

        if (processor != nullptr)
        {
            processor->setSelectedSpikeLocation(this->getSearchBoxSampleLocation());
        }
        valuesMap["searchBoxLocation"] = String(searchBoxLocation);
    }
    if (sliderThatWasMoved->getName() == "Subsamples Per Window")
    {
        subsamplesPerWindow = std::max(1, static_cast<int>(sliderThatWasMoved->getValue()));
        valuesMap["subsamplesPerWindow"] = String(subsamplesPerWindow);
    }
    if (sliderThatWasMoved->getName() == "Starting Sample")
    {
        startingSample = std::clamp(static_cast<int>(sliderThatWasMoved->getValue()), 0, DATA_CACHE_SIZE_SAMPLES - 1);
        valuesMap["startingSample"] = String(startingSample);
    }
    if (sliderThatWasMoved->getName() == "Search Box Width")
    {
        searchBoxWidth = std::max(1, static_cast<int>(sliderThatWasMoved->getValue()));
        valuesMap["searchBoxWidth"] = String(searchBoxWidth);

        if (processor != nullptr)
        {
            processor->setSelectedSpikeWindow(searchBoxWidth);
        }
    }
    if (sliderThatWasMoved == trackSpike_IncreaseRate_Slider)
    {
        trackSpike_IncreaseRate = static_cast<float>(sliderThatWasMoved->getValue());
        valuesMap["trackSpike_IncreaseRate"] = String(trackSpike_IncreaseRate, 2);
        trackSpike_IncreaseRate_Text->setText("+" + String(trackSpike_IncreaseRate, 2) + " V", juce::dontSendNotification);
        if (processor != nullptr)
        {
            processor->setTrackingIncreaseRate(trackSpike_IncreaseRate);
        }
    }
    if (sliderThatWasMoved == trackSpike_DecreaseRate_Slider)
    {
        trackSpike_DecreaseRate = static_cast<float>(sliderThatWasMoved->getValue());
        valuesMap["trackSpike_DecreaseRate"] = String(trackSpike_DecreaseRate, 2);
        trackSpike_DecreaseRate_Text->setText("-" + String(trackSpike_DecreaseRate, 2) + " V", juce::dontSendNotification);
        if (processor != nullptr)
        {
            processor->setTrackingDecreaseRate(trackSpike_DecreaseRate);
        }
    }
    if (sliderThatWasMoved == stimuliNumberSlider)
    {
        stimuli = static_cast<int>(sliderThatWasMoved->getValue());
        stimuliNumber->setText(String(stimuli), juce::dontSendNotification);
    }
}

void LfpLatencyProcessorVisualizerContentComponent::sliderDragEnded(Slider * /*sliderThatWasMoved*/)
{
    tryToSave();
}

void LfpLatencyProcessorVisualizerContentComponent::mouseWheelMove(const juce::MouseEvent &e, const juce::MouseWheelDetails &wheel)
{
    float deltaY = wheel.deltaY * (wheel.isReversed ? -1.0f : 1.0f);
    const float scale_factor = 1000.0f;
    const float scale_factor_pan = 1000.0f;
    if (e.mods.isCtrlDown())
    {
        const int maxSubsample = std::max(1, static_cast<int>(spectrogramControlPanel->getSubsamplesPerWindowMaximum()));
        subsamplesPerWindow = std::clamp(static_cast<int>((deltaY * scale_factor) + subsamplesPerWindow), 1, maxSubsample);
        spectrogramControlPanel->setSubsamplesPerWindowValue(subsamplesPerWindow, juce::dontSendNotification);
        valuesMap["subsamplesPerWindow"] = String(subsamplesPerWindow);
    }
    else
    {
        startingSample = std::clamp(static_cast<int>((deltaY * scale_factor_pan) + startingSample), 0, DATA_CACHE_SIZE_SAMPLES - 1);
        spectrogramControlPanel->setStartingSampleValue(startingSample, juce::dontSendNotification);
        valuesMap["startingSample"] = String(startingSample);
    }
}

std::unique_ptr<Component> LfpLatencyProcessorVisualizerContentComponent::createSetupView()
{
    std::unique_ptr<Component> view = std::make_unique<Component>("viewTest");
    view->setLookAndFeel(&this->getLookAndFeel());
    view->addAndMakeVisible(stimulusVoltageSlider);
    view->addAndMakeVisible(stimulusVoltageSliderLabel);

    view->addAndMakeVisible(stimulusVoltageMin_text);
    view->addAndMakeVisible(stimulusVoltageMin_textLabel);

    view->addAndMakeVisible(stimulusVoltageMax_text);
    view->addAndMakeVisible(stimulusVoltageMax_textLabel);

    view->addAndMakeVisible(stimulusVoltage_text);
    view->addAndMakeVisible(stimulusVoltage_textLabel);

    view->addAndMakeVisible(trackSpike_IncreaseRate_Slider);
    view->addAndMakeVisible(trackSpike_IncreaseRate_Text);
    view->addAndMakeVisible(trackSpike_IncreaseRate_Slider_Label);

    view->addAndMakeVisible(trackSpike_DecreaseRate_Slider);
    view->addAndMakeVisible(trackSpike_DecreaseRate_Text);
    view->addAndMakeVisible(trackSpike_DecreaseRate_Slider_Label);
    view->addAndMakeVisible(rightMiddlePanel);

    trackSpike_IncreaseRate_Text->setBounds(84, 101, 72, 24);
    trackSpike_IncreaseRate_Slider->setBounds(120, 130, 72, 72);
    trackSpike_IncreaseRate_Slider_Label->setBounds(156, 96, 105, 32);

    trackSpike_DecreaseRate_Text->setBounds(84, 221, 72, 24);
    trackSpike_DecreaseRate_Slider->setBounds(120, 250, 72, 72);
    trackSpike_DecreaseRate_Slider_Label->setBounds(156, 216, 105, 32);

    stimulusVoltageSlider->setBounds(12, 5, 55, 304);
    stimulusVoltageSliderLabel->setBounds(5, 290, 80, 50);

    stimulusVoltageMin_text->setBounds(84, 53, 72, 24);
    stimulusVoltageMin_textLabel->setBounds(156, 53, 105, 24); // x inverted

    stimulusVoltage_text->setBounds(84, 29, 72, 24);
    stimulusVoltage_textLabel->setBounds(156, 29, 115, 24); // x inverted

    stimulusVoltageMax_text->setBounds(84, 5, 72, 24);
    stimulusVoltageMax_textLabel->setBounds(156, 5, 105, 24); // x inverted

    view->setSize(270, 325);
    return view;
}

void LfpLatencyProcessorVisualizerContentComponent::buttonClicked(Button *buttonThatWasClicked)
{
    if (buttonThatWasClicked == extendedColorScaleToggleButton)
    {
        if (buttonThatWasClicked->getToggleState() == true)
        {
            // If using extended scale (eg when using file reader)
            spectrogramControlPanel->setImageThresholdRange(0, 10, 0);
            valuesMap["extendedColorScale"] = "1";
        }
        else
        {
            // If using regular scale (eg when using FPGA real time data)
            spectrogramControlPanel->setImageThresholdRange(0, 100, 0);
            valuesMap["extendedColorScale"] = "0";
        }
    }
    if (buttonThatWasClicked->getName() == "Setup")
    {
        if (activeCallOutBox != nullptr)
        {
            activeCallOutBox->setLookAndFeel(nullptr);
            activeCallOutBox->dismiss();
        }
        auto view = this->createSetupView();

        auto &setupBox = juce::CallOutBox::launchAsynchronously(std::move(view), otherControlPanel->getSetupBoundsInPanelParent(), this);
        setupBox.setLookAndFeel(apTrackLookAndFeel.get());
        activeCallOutBox = &setupBox;
    }
    if (buttonThatWasClicked->getName() == "Options")
    {
        if (activeCallOutBox != nullptr)
        {
            activeCallOutBox->setLookAndFeel(nullptr);
            activeCallOutBox->dismiss();
        }

        std::unique_ptr<Component> view = std::make_unique<Component>("viewTest");
        view->setLookAndFeel(&this->getLookAndFeel());

        view->addAndMakeVisible(colorStyleComboBox);
        view->addAndMakeVisible(colorStyleComboBoxLabel);

        view->addAndMakeVisible(extendedColorScaleToggleButton);
        view->addAndMakeVisible(extendedColorScaleToggleButtonLabel);

        view->addAndMakeVisible(triggerChannelComboBox);
        view->addAndMakeVisible(triggerChannelComboBoxLabel);

        view->addAndMakeVisible(dataChannelComboBox);
        view->addAndMakeVisible(dataChannelComboBoxLabel);

        view->addAndMakeVisible(stimuliNumber);
        view->addAndMakeVisible(stimuliNumberLabel);
        view->addAndMakeVisible(stimuliNumberSlider);
        view->addAndMakeVisible(rightMiddlePanel);

        colorStyleComboBox->setBounds(135, 10, 120, 24);
        colorStyleComboBoxLabel->setBounds(10, 10, 120, 24);

        extendedColorScaleToggleButton->setBounds(135, 40, 24, 24);
        extendedColorScaleToggleButtonLabel->setBounds(10, 40, 120, 24);

        triggerChannelComboBox->setBounds(135, 70, 120, 24);
        triggerChannelComboBoxLabel->setBounds(10, 70, 120, 24);

        dataChannelComboBox->setBounds(135, 100, 120, 24);
        dataChannelComboBoxLabel->setBounds(10, 100, 120, 24);

        rightMiddlePanel->setBounds(10, 160, 280, 140);
        view->setSize(300, 360);
        auto &setupBox = juce::CallOutBox::launchAsynchronously(std::move(view), otherControlPanel->getOptionsBoundsInPanelParent(), this);
        setupBox.setLookAndFeel(apTrackLookAndFeel.get());
        activeCallOutBox = &setupBox;
    }

    if (buttonThatWasClicked == addNewSpikeButton)
    {
        SpikeInfo ts = {};
        ts.threshold = detectionThreshold;
        ts.spikeSampleLatency = getSearchBoxSampleLocation();
        ts.windowSize = searchBoxWidth;

        if (processor != nullptr)
        {
            processor->addSpikeGroup(ts, true);
        }
        spikeTracker->updateContent();
    }
    tryToSave();
}

void LfpLatencyProcessorVisualizerContentComponent::tryToSave()
{
    if (!isSaving)
    {
        isSaving = true;
        LfpLatencyProcessor::saveRecoveryData(&valuesMap);
        isSaving = false;
    }
}

int LfpLatencyProcessorVisualizerContentComponent::getStartingSample() const
{
    return startingSample;
}

bool LfpLatencyProcessorVisualizerContentComponent::getExtendedColorScale() const
{
    return extendedColorScale;
}

int LfpLatencyProcessorVisualizerContentComponent::getSubsamplesPerWindow() const
{
    return subsamplesPerWindow;
}

float LfpLatencyProcessorVisualizerContentComponent::getLowImageThreshold() const
{
    return lowImageThreshold;
}

float LfpLatencyProcessorVisualizerContentComponent::getHighImageThreshold() const
{
    return highImageThreshold;
}

float LfpLatencyProcessorVisualizerContentComponent::getDetectionThreshold() const
{
    return detectionThreshold;
}

int LfpLatencyProcessorVisualizerContentComponent::getColorStyleComboBoxSelectedId() const
{
    return colorStyleComboBox->getSelectedId();
}

std::tuple<float, float, float, float, Colour> LfpLatencyProcessorVisualizerContentComponent::getSearchBoxInfo() const
{
    Colour colour = Colours::lightyellow;
    auto width = 3.0f;
    auto x = static_cast<float>(spectrogramPanel->getImageWidth()) - width;
    auto y = static_cast<float>(spectrogramPanel->getImageHeight() - searchBoxLocation);
    auto height = static_cast<float>((searchBoxWidth) * 2 + 1);

    return {x, y, width, height, colour};
}
