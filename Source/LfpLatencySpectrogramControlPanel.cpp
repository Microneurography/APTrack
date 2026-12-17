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
#include <algorithm>
#include <cmath>
#include <cstdlib>

namespace
{
bool parseFiniteFloat(const String &rawText, float &outValue)
{
    String cleaned = rawText.trim();
    const int uvIdx = cleaned.indexOfIgnoreCase("uv");
    if (uvIdx >= 0)
    {
        cleaned = cleaned.substring(0, uvIdx).trim();
    }

    if (cleaned.isEmpty())
    {
        return false;
    }

    const char *cStr = cleaned.toRawUTF8();
    char *endPtr = nullptr;
    const float parsed = std::strtof(cStr, &endPtr);
    if (endPtr == cStr || *endPtr != '\0' || !std::isfinite(parsed))
    {
        return false;
    }

    outValue = parsed;
    return true;
}

int presetIdFromRangeMax(double maxRangeUv)
{
    if (std::abs(maxRangeUv - 10.0) < 1.0e-3)
        return 1;
    if (std::abs(maxRangeUv - 100.0) < 1.0e-3)
        return 2;
    if (std::abs(maxRangeUv - 500.0) < 1.0e-3)
        return 3;
    if (std::abs(maxRangeUv - 1000.0) < 1.0e-3)
        return 4;
    return 0;
}

double rangeMaxFromPresetId(int presetId)
{
    switch (presetId)
    {
        case 1: return 10.0;
        case 2: return 100.0;
        case 3: return 500.0;
        case 4: return 1000.0;
        default: return 0.0;
    }
}

void configureTimeSlider(Slider &slider,
                         Label &label,
                         const String &sliderName,
                         const String &labelText,
                         const String &tooltipText,
                         Slider::Listener *listener)
{
    slider.setSliderStyle(Slider::LinearHorizontal);
    slider.setTextBoxStyle(Slider::TextBoxRight, false, 70, 20);
    slider.setTextValueSuffix(" ms");
    slider.setNumDecimalPlacesToDisplay(2);
    slider.setName(sliderName);
    slider.setTooltip(tooltipText);
    slider.setColour(Slider::backgroundColourId, juce::Colour(0xff262930));
    slider.setColour(Slider::trackColourId, juce::Colour(0xff5b9bd5));
    slider.setColour(Slider::thumbColourId, juce::Colour(0xffe8ecf2));
    slider.setColour(Slider::textBoxTextColourId, juce::Colour(0xffe8ecf2));
    slider.setColour(Slider::textBoxBackgroundColourId, juce::Colour(0xff262930));
    slider.setColour(Slider::textBoxOutlineColourId, juce::Colour(0xff4a4f59));
    slider.setColour(Slider::textBoxHighlightColourId, juce::Colour(0xff3d6fa5));
    slider.addListener(listener);

    label.setText(labelText, juce::dontSendNotification);
    label.setFont(juce::Font(juce::FontOptions(11.0f)));
    label.setColour(Label::textColourId, juce::Colours::white);
    label.setJustificationType(juce::Justification::centredLeft);
}

void configureThresholdEdit(TextEditor &edit,
                            Label &header,
                            const String &headerText,
                            juce::Colour headerColour,
                            const String &tooltipText,
                            TextEditor::Listener *listener)
{
    header.setText(headerText, juce::dontSendNotification);
    header.setFont(juce::Font(juce::FontOptions(10.5f)));
    header.setColour(Label::textColourId, headerColour);
    header.setJustificationType(juce::Justification::centred);

    edit.setMultiLine(false);
    edit.setReturnKeyStartsNewLine(false);
    edit.setSelectAllWhenFocused(true);
    edit.setFont(juce::Font(juce::FontOptions(11.0f)));
    edit.setJustification(juce::Justification::centred);
    edit.setColour(TextEditor::backgroundColourId, juce::Colour(0xff262930));
    edit.setColour(TextEditor::textColourId, juce::Colour(0xffe8ecf2));
    edit.setColour(TextEditor::outlineColourId, juce::Colour(0xff4a4f59));
    edit.setColour(TextEditor::focusedOutlineColourId, juce::Colour(0xff6b8fc9));
    edit.setColour(TextEditor::highlightColourId, juce::Colour(0xff3d6fa5));
    edit.setTooltip(tooltipText);
    edit.addListener(listener);
}
} // namespace

LfpLatencySpectrogramControlPanel::LfpLatencySpectrogramControlPanel(LfpLatencyProcessorVisualizerContentComponent *content)
{
    cachedStartingSample = (content != nullptr)
        ? std::clamp(content->getStartingSample(), 0, getMaxStartingSample())
        : 0;
    cachedSubsamplesPerWindow = (content != nullptr)
        ? std::clamp(content->getSubsamplesPerWindow(), 1, getMaxSubsamplesPerWindow())
        : 60;
    cachedSearchBoxWidth = 3;

    startingSampleLabel = std::make_unique<Label>("StartLatencyLabel");
    startingSampleSlider = std::make_unique<Slider>();
    configureTimeSlider(*startingSampleSlider,
                        *startingSampleLabel,
                        "Start Latency",
                        "Start Latency",
                        "Start latency offset from stimulus trigger (ms)",
                        this);

    subsamplesPerWindowLabel = std::make_unique<Label>("WindowSpanLabel");
    subsamplesPerWindowSlider = std::make_unique<Slider>();
    configureTimeSlider(*subsamplesPerWindowSlider,
                        *subsamplesPerWindowLabel,
                        "Window Span",
                        "Window Span",
                        "Total spectrogram vertical time span (ms)",
                        this);

    searchBoxWidthLabel = std::make_unique<Label>("SearchWindowLabel");
    searchBoxWidthSlider = std::make_unique<Slider>();
    configureTimeSlider(*searchBoxWidthSlider,
                        *searchBoxWidthLabel,
                        "Search Window",
                        "Search Window",
                        "Search window half-width around target latency (ms)",
                        this);

    updateTimeSliderRanges(juce::dontSendNotification);

    imageThreshold = std::make_unique<LfpLatencyLabelHorizontalSlider>("Image Threshold");
    if (content != nullptr && content->getExtendedColorScale())
    {
        imageThreshold->setSliderRange(0.0, 10.0, 0.0);
    }
    else
    {
        imageThreshold->setSliderRange(0.0, 100.0, 0.0);
    }

    if (content != nullptr)
    {
        imageThreshold->addSliderListener(content);
        imageThreshold->setSliderMaxValue(content->getHighImageThreshold(), juce::dontSendNotification);
        imageThreshold->setSliderValue(content->getDetectionThreshold(), juce::dontSendNotification);
        imageThreshold->setSliderMinValue(content->getLowImageThreshold(), juce::dontSendNotification);
    }
    imageThreshold->addSliderListener(this);
    if (auto *thresholdSlider = dynamic_cast<Slider *>(imageThreshold->getChildComponent(1)))
    {
        thresholdSlider->setTooltip("Adjust low, detection, and high spectrogram thresholds (uV)");
    }

    lowHeaderLabel = std::make_unique<Label>("LowHeader");
    detHeaderLabel = std::make_unique<Label>("DetHeader");
    highHeaderLabel = std::make_unique<Label>("HighHeader");
    rangeHeaderLabel = std::make_unique<Label>("RangeHeader");

    lowEdit = std::make_unique<TextEditor>("LowThresholdEdit");
    detEdit = std::make_unique<TextEditor>("DetectionThresholdEdit");
    highEdit = std::make_unique<TextEditor>("HighThresholdEdit");

    configureThresholdEdit(*lowEdit,
                           *lowHeaderLabel,
                           "Low uV",
                           juce::Colours::lightgrey,
                           "Low spectrogram display threshold in microvolts (uV)",
                           this);
    configureThresholdEdit(*detEdit,
                           *detHeaderLabel,
                           "Det uV",
                           juce::Colour(0xff81c784),
                           "Spike detection threshold in microvolts (uV)",
                           this);
    configureThresholdEdit(*highEdit,
                           *highHeaderLabel,
                           "High uV",
                           juce::Colour(0xffff8a80),
                           "High spectrogram display threshold in microvolts (uV)",
                           this);

    rangeHeaderLabel->setText("Range", juce::dontSendNotification);
    rangeHeaderLabel->setFont(juce::Font(juce::FontOptions(10.5f)));
    rangeHeaderLabel->setColour(Label::textColourId, juce::Colours::lightgrey);
    rangeHeaderLabel->setJustificationType(juce::Justification::centred);

    rangeComboBox = std::make_unique<ComboBox>("RangePresetComboBox");
    rangeComboBox->addItem("0-10 uV", 1);
    rangeComboBox->addItem("0-100 uV", 2);
    rangeComboBox->addItem("0-500 uV", 3);
    rangeComboBox->addItem("0-1000 uV", 4);
    rangeComboBox->setJustificationType(Justification::centredLeft);
    rangeComboBox->setColour(ComboBox::backgroundColourId, juce::Colour(0xff262930));
    rangeComboBox->setColour(ComboBox::textColourId, juce::Colour(0xffe8ecf2));
    rangeComboBox->setColour(ComboBox::outlineColourId, juce::Colour(0xff4a4f59));
    rangeComboBox->setColour(ComboBox::arrowColourId, juce::Colour(0xffc8cdd6));
    rangeComboBox->setTooltip("Select voltage scale range preset for thresholds (uV)");
    rangeComboBox->addListener(this);

    syncRangeComboBoxFromSlider();
    syncThresholdEditsFromSlider(true);

    collapseToggleButton = std::make_unique<TextButton>("Hide Controls");
    collapseToggleButton->setColour(TextButton::buttonColourId, juce::Colour(0xff2b2f38));
    collapseToggleButton->setColour(TextButton::buttonOnColourId, juce::Colour(0xff2b2f38));
    collapseToggleButton->setColour(TextButton::textColourOffId, juce::Colour(0xffc8cdd6));
    collapseToggleButton->setColour(TextButton::textColourOnId, juce::Colour(0xffe8ecf2));
    collapseToggleButton->setTooltip("Collapse latency and threshold controls to enlarge the spectrogram");
    collapseToggleButton->onClick = [this]()
    {
        setCollapsed(!collapsed, true);
    };

    addAndMakeVisible(collapseToggleButton.get());

    addAndMakeVisible(startingSampleLabel.get());
    addAndMakeVisible(startingSampleSlider.get());
    addAndMakeVisible(subsamplesPerWindowLabel.get());
    addAndMakeVisible(subsamplesPerWindowSlider.get());
    addAndMakeVisible(searchBoxWidthLabel.get());
    addAndMakeVisible(searchBoxWidthSlider.get());

    addAndMakeVisible(lowHeaderLabel.get());
    addAndMakeVisible(detHeaderLabel.get());
    addAndMakeVisible(highHeaderLabel.get());
    addAndMakeVisible(rangeHeaderLabel.get());
    addAndMakeVisible(lowEdit.get());
    addAndMakeVisible(detEdit.get());
    addAndMakeVisible(highEdit.get());
    addAndMakeVisible(rangeComboBox.get());
    addAndMakeVisible(imageThreshold.get());
}

LfpLatencySpectrogramControlPanel::~LfpLatencySpectrogramControlPanel()
{
    if (startingSampleSlider != nullptr)
        startingSampleSlider->removeListener(this);
    if (subsamplesPerWindowSlider != nullptr)
        subsamplesPerWindowSlider->removeListener(this);
    if (searchBoxWidthSlider != nullptr)
        searchBoxWidthSlider->removeListener(this);
    if (lowEdit != nullptr)
        lowEdit->removeListener(this);
    if (detEdit != nullptr)
        detEdit->removeListener(this);
    if (highEdit != nullptr)
        highEdit->removeListener(this);
    if (rangeComboBox != nullptr)
        rangeComboBox->removeListener(this);
}

bool LfpLatencySpectrogramControlPanel::isCollapsed() const
{
    return collapsed;
}

void LfpLatencySpectrogramControlPanel::setCollapsed(bool shouldCollapse, bool notify)
{
    if (collapsed == shouldCollapse)
    {
        return;
    }

    collapsed = shouldCollapse;
    if (collapseToggleButton != nullptr)
    {
        collapseToggleButton->setButtonText(collapsed ? "Show Controls" : "Hide Controls");
        collapseToggleButton->setTooltip(collapsed
                                             ? "Expand latency and threshold controls"
                                             : "Collapse latency and threshold controls to enlarge the spectrogram");
    }

    updateChildVisibility();
    resized();
    repaint();

    if (notify && onCollapsedChanged)
    {
        onCollapsedChanged(collapsed);
    }
}

int LfpLatencySpectrogramControlPanel::getPreferredHeight() const
{
    return collapsed ? kCollapsedHeight : kExpandedHeight;
}

void LfpLatencySpectrogramControlPanel::updateChildVisibility()
{
    const bool show = !collapsed;
    if (startingSampleLabel) startingSampleLabel->setVisible(show);
    if (startingSampleSlider) startingSampleSlider->setVisible(show);
    if (subsamplesPerWindowLabel) subsamplesPerWindowLabel->setVisible(show);
    if (subsamplesPerWindowSlider) subsamplesPerWindowSlider->setVisible(show);
    if (searchBoxWidthLabel) searchBoxWidthLabel->setVisible(show);
    if (searchBoxWidthSlider) searchBoxWidthSlider->setVisible(show);
    if (lowHeaderLabel) lowHeaderLabel->setVisible(show);
    if (detHeaderLabel) detHeaderLabel->setVisible(show);
    if (highHeaderLabel) highHeaderLabel->setVisible(show);
    if (rangeHeaderLabel) rangeHeaderLabel->setVisible(show);
    if (lowEdit) lowEdit->setVisible(show);
    if (detEdit) detEdit->setVisible(show);
    if (highEdit) highEdit->setVisible(show);
    if (rangeComboBox) rangeComboBox->setVisible(show);
    if (imageThreshold) imageThreshold->setVisible(show);
}

void LfpLatencySpectrogramControlPanel::paint(Graphics &g)
{
    if (collapsed)
    {
        return;
    }

    const auto drawCard = [&g](const Rectangle<int> &cardBounds)
    {
        if (cardBounds.isEmpty())
            return;
        const auto fBounds = cardBounds.toFloat().reduced(0.5f);
        g.setColour(juce::Colour(0xff343840));
        g.fillRoundedRectangle(fBounds, 4.0f);
        g.setColour(juce::Colour(0xff4a4f59));
        g.drawRoundedRectangle(fBounds, 4.0f, 1.0f);
    };

    drawCard(leftCardBounds);
    drawCard(rightCardBounds);
}

void LfpLatencySpectrogramControlPanel::paintOverChildren(Graphics &g)
{
    if (collapseToggleButton == nullptr || !collapseToggleButton->isVisible())
    {
        return;
    }

    const auto btnBounds = collapseToggleButton->getBounds().toFloat();
    if (btnBounds.isEmpty())
    {
        return;
    }

    const float cx = btnBounds.getX() + 10.0f;
    const float cy = btnBounds.getCentreY();
    juce::Path chevron;
    if (collapsed)
    {
        chevron.addTriangle(cx - 2.5f, cy - 4.0f,
                            cx - 2.5f, cy + 4.0f,
                            cx + 3.5f, cy);
    }
    else
    {
        chevron.addTriangle(cx - 4.0f, cy - 2.5f,
                            cx + 4.0f, cy - 2.5f,
                            cx, cy + 3.5f);
    }

    g.setColour(juce::Colour(0xffc8cdd6));
    g.fillPath(chevron);
}

void LfpLatencySpectrogramControlPanel::resized()
{
    auto bounds = getLocalBounds().reduced(3, 3);
    if (collapseToggleButton != nullptr)
    {
        collapseToggleButton->setBounds(bounds.removeFromTop(kHeaderHeight));
    }

    if (collapsed)
    {
        leftCardBounds = {};
        rightCardBounds = {};
        return;
    }

    bounds.removeFromTop(3);
    const int cardGap = 6;
    const int rightCardWidth = std::max(182, static_cast<int>(std::round(bounds.getWidth() * 0.44)));
    const int leftCardWidth = std::max(120, bounds.getWidth() - rightCardWidth - cardGap);

    leftCardBounds = bounds.withWidth(leftCardWidth);
    rightCardBounds = bounds.withTrimmedLeft(leftCardWidth + cardGap);

    // Left card: 3 sample-rate-aware millisecond sliders
    auto leftInner = leftCardBounds.reduced(6, 4);
    const int rowGap = 2;
    const int rowHeight = std::max(18, (leftInner.getHeight() - 2 * rowGap) / 3);
    const int labelWidth = std::clamp(static_cast<int>(std::round(leftInner.getWidth() * 0.38)), 78, 104);

    auto layoutSliderRow = [&](Rectangle<int> rowBounds, Label &lbl, Slider &slider)
    {
        lbl.setBounds(rowBounds.removeFromLeft(labelWidth));
        rowBounds.removeFromLeft(4);
        slider.setBounds(rowBounds);
    };

    auto row1 = leftInner.removeFromTop(rowHeight);
    leftInner.removeFromTop(rowGap);
    auto row2 = leftInner.removeFromTop(rowHeight);
    leftInner.removeFromTop(rowGap);
    auto row3 = leftInner;

    layoutSliderRow(row1, *startingSampleLabel, *startingSampleSlider);
    layoutSliderRow(row2, *subsamplesPerWindowLabel, *subsamplesPerWindowSlider);
    layoutSliderRow(row3, *searchBoxWidthLabel, *searchBoxWidthSlider);

    // Right card: top row (Low/Det/High uV edits + Range ComboBox), bottom (3-thumb slider)
    auto rightInner = rightCardBounds.reduced(6, 4);
    const int headerHeight = 12;
    const int controlHeight = 22;
    auto headerRow = rightInner.removeFromTop(headerHeight);
    auto controlRow = rightInner.removeFromTop(controlHeight);
    rightInner.removeFromTop(3);
    imageThreshold->setBounds(rightInner);

    const int colGap = 4;
    const int rangeWidth = std::clamp(static_cast<int>(std::round(controlRow.getWidth() * 0.42)), 74, 98);
    const int editsTotalWidth = std::max(60, controlRow.getWidth() - rangeWidth - 3 * colGap);
    const int editWidth = std::max(20, editsTotalWidth / 3);

    lowHeaderLabel->setBounds(headerRow.removeFromLeft(editWidth));
    headerRow.removeFromLeft(colGap);
    detHeaderLabel->setBounds(headerRow.removeFromLeft(editWidth));
    headerRow.removeFromLeft(colGap);
    highHeaderLabel->setBounds(headerRow.removeFromLeft(editWidth));
    headerRow.removeFromLeft(colGap);
    rangeHeaderLabel->setBounds(headerRow);

    lowEdit->setBounds(controlRow.removeFromLeft(editWidth));
    controlRow.removeFromLeft(colGap);
    detEdit->setBounds(controlRow.removeFromLeft(editWidth));
    controlRow.removeFromLeft(colGap);
    highEdit->setBounds(controlRow.removeFromLeft(editWidth));
    controlRow.removeFromLeft(colGap);
    rangeComboBox->setBounds(controlRow);
}

void LfpLatencySpectrogramControlPanel::sliderValueChanged(Slider *sliderThatWasMoved)
{
    if (sliderThatWasMoved == startingSampleSlider.get())
    {
        cachedStartingSample = msToStartingSample(startingSampleSlider->getValue());
        if (onStartingSampleChanged)
            onStartingSampleChanged(cachedStartingSample);
        if (!suppressInteractionFinished && activeDragSlider != startingSampleSlider.get())
        {
            if (onInteractionFinished)
                onInteractionFinished();
        }
    }
    else if (sliderThatWasMoved == subsamplesPerWindowSlider.get())
    {
        cachedSubsamplesPerWindow = msToSubsamples(subsamplesPerWindowSlider->getValue());
        if (onSubsamplesPerWindowChanged)
            onSubsamplesPerWindowChanged(cachedSubsamplesPerWindow);
        if (!suppressInteractionFinished && activeDragSlider != subsamplesPerWindowSlider.get())
        {
            if (onInteractionFinished)
                onInteractionFinished();
        }
    }
    else if (sliderThatWasMoved == searchBoxWidthSlider.get())
    {
        cachedSearchBoxWidth = msToSearchBoxWidth(searchBoxWidthSlider->getValue());
        if (onSearchBoxWidthChanged)
            onSearchBoxWidthChanged(cachedSearchBoxWidth);
        if (!suppressInteractionFinished && activeDragSlider != searchBoxWidthSlider.get())
        {
            if (onInteractionFinished)
                onInteractionFinished();
        }
    }
    else if (imageThreshold != nullptr && sliderThatWasMoved == imageThreshold->getChildComponent(1))
    {
        syncThresholdEditsFromSlider(false);
    }
}

void LfpLatencySpectrogramControlPanel::sliderDragStarted(Slider *slider)
{
    activeDragSlider = slider;
}

void LfpLatencySpectrogramControlPanel::sliderDragEnded(Slider *slider)
{
    if (activeDragSlider == slider)
        activeDragSlider = nullptr;

    if (onInteractionFinished)
        onInteractionFinished();
}

void LfpLatencySpectrogramControlPanel::textEditorTextChanged(TextEditor &editor)
{
    if (!isUpdatingThresholdEdits)
        dirtyThresholdEditor = &editor;
}

void LfpLatencySpectrogramControlPanel::textEditorReturnKeyPressed(TextEditor &editor)
{
    dirtyThresholdEditor = nullptr;
    commitThresholdEdit(editor);
    editor.giveAwayKeyboardFocus();
}

void LfpLatencySpectrogramControlPanel::textEditorEscapeKeyPressed(TextEditor &editor)
{
    dirtyThresholdEditor = nullptr;
    syncThresholdEditsFromSlider(true);
    editor.giveAwayKeyboardFocus();
}

void LfpLatencySpectrogramControlPanel::textEditorFocusLost(TextEditor &editor)
{
    if (dirtyThresholdEditor == &editor)
    {
        dirtyThresholdEditor = nullptr;
        commitThresholdEdit(editor);
    }
}

void LfpLatencySpectrogramControlPanel::comboBoxChanged(ComboBox *comboBoxThatHasChanged)
{
    if (comboBoxThatHasChanged != rangeComboBox.get())
        return;

    const double maxRangeUv = rangeMaxFromPresetId(rangeComboBox->getSelectedId());
    if (maxRangeUv <= 0.0)
        return;

    imageThreshold->setSliderRange(0.0, maxRangeUv, 0.0);
    syncThresholdEditsFromSlider(true);

    if (onScalePresetChanged)
        onScalePresetChanged(maxRangeUv);
    if (onInteractionFinished)
        onInteractionFinished();
}

void LfpLatencySpectrogramControlPanel::setSampleRate(double newSampleRateHz)
{
    sampleRateHz = (std::isfinite(newSampleRateHz) && newSampleRateHz > 0.0) ? newSampleRateHz : 30000.0;
    updateTimeSliderRanges(juce::dontSendNotification);
}

void LfpLatencySpectrogramControlPanel::setImageThresholdRange(double newMinimum, double newMaximum, double newInterval)
{
    imageThreshold->setSliderRange(newMinimum, newMaximum, newInterval);
    syncRangeComboBoxFromSlider();
    syncThresholdEditsFromSlider(false);
}

void LfpLatencySpectrogramControlPanel::setSelectedScalePreset(double maxRangeUv, juce::NotificationType notification)
{
    const int presetId = presetIdFromRangeMax(maxRangeUv);
    if (maxRangeUv > 0.0)
    {
        imageThreshold->setSliderRange(0.0, maxRangeUv, 0.0);
        syncThresholdEditsFromSlider(false);
    }
    rangeComboBox->setSelectedId(presetId, juce::dontSendNotification);

    if (notification != juce::dontSendNotification && maxRangeUv > 0.0)
    {
        if (onScalePresetChanged)
            onScalePresetChanged(maxRangeUv);
        if (onInteractionFinished)
            onInteractionFinished();
    }
}

void LfpLatencySpectrogramControlPanel::setHighImageThresholdText(const String &newText)
{
    if (isUpdatingThresholdEdits || highEdit == nullptr || highEdit->hasKeyboardFocus(true))
        return;
    const juce::ScopedValueSetter<bool> guard(isUpdatingThresholdEdits, true);
    highEdit->setText(stripUvSuffix(newText), juce::dontSendNotification);
}

void LfpLatencySpectrogramControlPanel::setDetectionThresholdText(const String &newText)
{
    if (isUpdatingThresholdEdits || detEdit == nullptr || detEdit->hasKeyboardFocus(true))
        return;
    const juce::ScopedValueSetter<bool> guard(isUpdatingThresholdEdits, true);
    detEdit->setText(stripUvSuffix(newText), juce::dontSendNotification);
}

void LfpLatencySpectrogramControlPanel::setLowImageThresholdText(const String &newText)
{
    if (isUpdatingThresholdEdits || lowEdit == nullptr || lowEdit->hasKeyboardFocus(true))
        return;
    const juce::ScopedValueSetter<bool> guard(isUpdatingThresholdEdits, true);
    lowEdit->setText(stripUvSuffix(newText), juce::dontSendNotification);
}

void LfpLatencySpectrogramControlPanel::setStartingSampleValue(double newValue, juce::NotificationType notification)
{
    cachedStartingSample = std::clamp(static_cast<int>(std::llround(newValue)), 0, getMaxStartingSample());
    const juce::ScopedValueSetter<bool> guard(suppressInteractionFinished, true);
    startingSampleSlider->setValue(startingSampleToMs(cachedStartingSample), notification);
}

void LfpLatencySpectrogramControlPanel::setSubsamplesPerWindowValue(double newValue, juce::NotificationType notification)
{
    cachedSubsamplesPerWindow = std::clamp(static_cast<int>(std::llround(newValue)), 1, getMaxSubsamplesPerWindow());
    const juce::ScopedValueSetter<bool> guard(suppressInteractionFinished, true);
    subsamplesPerWindowSlider->setValue(subsamplesToMs(cachedSubsamplesPerWindow), notification);
}

double LfpLatencySpectrogramControlPanel::getSubsamplesPerWindowValue() const
{
    return static_cast<double>(cachedSubsamplesPerWindow);
}

double LfpLatencySpectrogramControlPanel::getSubsamplesPerWindowMaximum() const
{
    return static_cast<double>(getMaxSubsamplesPerWindow());
}

double LfpLatencySpectrogramControlPanel::getSubsamplesPerWindowMinimum() const
{
    return 1.0;
}

void LfpLatencySpectrogramControlPanel::changeSubsamplesPerWindowValue(double deltaValue)
{
    setSubsamplesPerWindowValue(getSubsamplesPerWindowValue() + deltaValue, juce::sendNotificationSync);
}

double LfpLatencySpectrogramControlPanel::getStartingSampleValue() const
{
    return static_cast<double>(cachedStartingSample);
}

double LfpLatencySpectrogramControlPanel::getStartingSampleMaximum() const
{
    return static_cast<double>(getMaxStartingSample());
}

double LfpLatencySpectrogramControlPanel::getStartingSampleMinimum() const
{
    return 0.0;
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
    syncThresholdEditsFromSlider(false);
}

void LfpLatencySpectrogramControlPanel::setImageThresholdMaxValue(double newValue, juce::NotificationType notification)
{
    imageThreshold->setSliderMaxValue(newValue, notification);
    syncThresholdEditsFromSlider(false);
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
    syncThresholdEditsFromSlider(false);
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
    cachedSearchBoxWidth = std::clamp(static_cast<int>(std::llround(newValue)),
                                      kMinSearchBoxWidthSamples,
                                      kMaxSearchBoxWidthSamples);
    const juce::ScopedValueSetter<bool> guard(suppressInteractionFinished, true);
    searchBoxWidthSlider->setValue(searchBoxWidthToMs(cachedSearchBoxWidth), notification);
}

int LfpLatencySpectrogramControlPanel::getMaxStartingSample()
{
    return std::max(0, DATA_CACHE_SIZE_SAMPLES - 1);
}

int LfpLatencySpectrogramControlPanel::getMaxSubsamplesPerWindow()
{
    return std::max(1, static_cast<int>(std::round(DATA_CACHE_SIZE_SAMPLES / SPECTROGRAM_HEIGHT)));
}

double LfpLatencySpectrogramControlPanel::startingSampleToMs(int samples) const
{
    return static_cast<double>(samples) * 1000.0 / sampleRateHz;
}

int LfpLatencySpectrogramControlPanel::msToStartingSample(double ms) const
{
    const int samples = static_cast<int>(std::llround(ms * sampleRateHz / 1000.0));
    return std::clamp(samples, 0, getMaxStartingSample());
}

double LfpLatencySpectrogramControlPanel::subsamplesToMs(int spw) const
{
    return static_cast<double>(spw) * static_cast<double>(SPECTROGRAM_HEIGHT) * 1000.0 / sampleRateHz;
}

int LfpLatencySpectrogramControlPanel::msToSubsamples(double ms) const
{
    const int spw = static_cast<int>(std::llround(ms * sampleRateHz / (1000.0 * static_cast<double>(SPECTROGRAM_HEIGHT))));
    return std::clamp(spw, 1, getMaxSubsamplesPerWindow());
}

double LfpLatencySpectrogramControlPanel::searchBoxWidthToMs(int halfSamples) const
{
    return static_cast<double>(halfSamples) * 1000.0 / sampleRateHz;
}

int LfpLatencySpectrogramControlPanel::msToSearchBoxWidth(double ms) const
{
    const int halfSamples = static_cast<int>(std::llround(ms * sampleRateHz / 1000.0));
    return std::clamp(halfSamples, kMinSearchBoxWidthSamples, kMaxSearchBoxWidthSamples);
}

void LfpLatencySpectrogramControlPanel::updateTimeSliderRanges(juce::NotificationType notification)
{
    const juce::ScopedValueSetter<bool> guard(suppressInteractionFinished, true);

    startingSampleSlider->setRange(0.0, startingSampleToMs(getMaxStartingSample()), 0.0);
    startingSampleSlider->setValue(startingSampleToMs(cachedStartingSample), notification);

    subsamplesPerWindowSlider->setRange(subsamplesToMs(1),
                                        subsamplesToMs(getMaxSubsamplesPerWindow()),
                                        0.0);
    subsamplesPerWindowSlider->setValue(subsamplesToMs(cachedSubsamplesPerWindow), notification);

    searchBoxWidthSlider->setRange(searchBoxWidthToMs(kMinSearchBoxWidthSamples),
                                   searchBoxWidthToMs(kMaxSearchBoxWidthSamples),
                                   0.0);
    searchBoxWidthSlider->setValue(searchBoxWidthToMs(cachedSearchBoxWidth), notification);
}

void LfpLatencySpectrogramControlPanel::syncThresholdEditsFromSlider(bool forceUpdate)
{
    if (isUpdatingThresholdEdits || imageThreshold == nullptr)
        return;

    const juce::ScopedValueSetter<bool> guard(isUpdatingThresholdEdits, true);

    if (lowEdit != nullptr && (forceUpdate || !lowEdit->hasKeyboardFocus(true)))
        lowEdit->setText(String(imageThreshold->getSliderMinValue(), 1), juce::dontSendNotification);
    if (detEdit != nullptr && (forceUpdate || !detEdit->hasKeyboardFocus(true)))
        detEdit->setText(String(imageThreshold->getSliderValue(), 1), juce::dontSendNotification);
    if (highEdit != nullptr && (forceUpdate || !highEdit->hasKeyboardFocus(true)))
        highEdit->setText(String(imageThreshold->getSliderMaxValue(), 1), juce::dontSendNotification);
}

void LfpLatencySpectrogramControlPanel::syncRangeComboBoxFromSlider()
{
    if (rangeComboBox == nullptr || imageThreshold == nullptr)
        return;

    const double minRange = imageThreshold->getSliderMinimum();
    const double maxRange = imageThreshold->getSliderMaximum();
    const int presetId = (std::abs(minRange) < 1.0e-6) ? presetIdFromRangeMax(maxRange) : 0;
    rangeComboBox->setSelectedId(presetId, juce::dontSendNotification);
}

void LfpLatencySpectrogramControlPanel::commitThresholdEdit(TextEditor &editor)
{
    if (isUpdatingThresholdEdits || imageThreshold == nullptr)
        return;

    float parsed = 0.0f;
    if (!parseFiniteFloat(editor.getText(), parsed))
    {
        syncThresholdEditsFromSlider(true);
        return;
    }

    const float minRange = static_cast<float>(imageThreshold->getSliderMinimum());
    const float maxRange = static_cast<float>(imageThreshold->getSliderMaximum());
    const float clamped = std::clamp(parsed, minRange, maxRange);

    float low = static_cast<float>(imageThreshold->getSliderMinValue());
    float det = static_cast<float>(imageThreshold->getSliderValue());
    float high = static_cast<float>(imageThreshold->getSliderMaxValue());

    if (&editor == lowEdit.get())
    {
        low = clamped;
        det = std::max(det, low);
        high = std::max(high, det);
    }
    else if (&editor == detEdit.get())
    {
        det = clamped;
        low = std::min(low, det);
        high = std::max(high, det);
    }
    else if (&editor == highEdit.get())
    {
        high = clamped;
        det = std::min(det, high);
        low = std::min(low, det);
    }

    low = std::clamp(low, minRange, maxRange);
    det = std::clamp(det, low, maxRange);
    high = std::clamp(high, det, maxRange);

    if (static_cast<double>(high) > imageThreshold->getSliderMaxValue())
        imageThreshold->setSliderMaxValue(high, juce::dontSendNotification);
    if (static_cast<double>(low) < imageThreshold->getSliderMinValue())
        imageThreshold->setSliderMinValue(low, juce::dontSendNotification);
    imageThreshold->setSliderValue(det, juce::dontSendNotification);
    imageThreshold->setSliderMinValue(low, juce::dontSendNotification);
    imageThreshold->setSliderMaxValue(high, juce::dontSendNotification);
    imageThreshold->setSliderValue(det, juce::dontSendNotification);

    syncThresholdEditsFromSlider(true);

    if (onThresholdsEdited)
        onThresholdsEdited(low, det, high);
    if (onInteractionFinished)
        onInteractionFinished();
}

String LfpLatencySpectrogramControlPanel::stripUvSuffix(const String &text)
{
    String cleaned = text.trim();
    const int uvIdx = cleaned.indexOfIgnoreCase("uv");
    if (uvIdx >= 0)
    {
        cleaned = cleaned.substring(0, uvIdx).trim();
    }
    return cleaned;
}
