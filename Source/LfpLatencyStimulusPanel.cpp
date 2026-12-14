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

#include "LfpLatencyStimulusPanel.h"
#include <algorithm>
#include <cmath>
#include <cstdlib>

namespace
{
bool parseVoltageText(const String &rawText, float &outValue)
{
    String cleaned = rawText.trim();
    const int vIdx = cleaned.indexOfIgnoreCase("v");
    if (vIdx >= 0)
    {
        cleaned = cleaned.substring(0, vIdx).trim();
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

void styleEditableVoltagePill(Label &label, const String &tooltip, bool bold, float fontSize)
{
    label.setEditable(false, true, true);
    label.setJustificationType(Justification::centred);
    auto font = juce::Font(juce::FontOptions(fontSize));
    if (bold)
    {
        font = font.boldened();
    }
    label.setFont(font);
    label.setColour(Label::backgroundColourId, juce::Colour(0xff262930));
    label.setColour(Label::outlineColourId, juce::Colour(0xff4a4f59));
    label.setColour(Label::textColourId, juce::Colour(0xffe8ecf2));
    label.setColour(Label::backgroundWhenEditingColourId, juce::Colour(0xff1e2128));
    label.setColour(Label::outlineWhenEditingColourId, juce::Colour(0xff6b8afd));
    label.setColour(Label::textWhenEditingColourId, juce::Colours::white);
    label.setTooltip(tooltip);
}

void configureStepRateSlider(Slider &slider,
                             Label &label,
                             const String &labelText,
                             const String &prefix,
                             const String &tooltipText,
                             Slider::Listener *listener)
{
    slider.setSliderStyle(Slider::LinearHorizontal);
    slider.setTextBoxStyle(Slider::TextBoxRight, false, 64, 18);
    slider.setRange(0.0, 0.10, 0.01);
    slider.setNumDecimalPlacesToDisplay(2);
    slider.textFromValueFunction = [prefix](double val)
    {
        return prefix + String(val, 2) + " V";
    };
    slider.valueFromTextFunction = [](const String &text)
    {
        String cleaned = text.trim();
        cleaned = cleaned.replace("±", "").replace("+", "").replace("-", "");
        float parsed = 0.01f;
        if (parseVoltageText(cleaned, parsed))
        {
            return static_cast<double>(std::clamp(std::abs(parsed), 0.0f, 0.10f));
        }
        return 0.01;
    };
    slider.setTooltip(tooltipText);
    slider.setColour(Slider::backgroundColourId, juce::Colour(0xff262930));
    slider.setColour(Slider::trackColourId, juce::Colour(0xff5b9bd5));
    slider.setColour(Slider::thumbColourId, juce::Colour(0xffe8ecf2));
    slider.setColour(Slider::textBoxTextColourId, juce::Colour(0xffe8ecf2));
    slider.setColour(Slider::textBoxBackgroundColourId, juce::Colour(0xff262930));
    slider.setColour(Slider::textBoxOutlineColourId, juce::Colour(0xff4a4f59));
    slider.setColour(Slider::textBoxHighlightColourId, juce::Colour(0xff3d6fa5));
    slider.addListener(listener);

    label.setText(labelText, dontSendNotification);
    label.setFont(juce::Font(juce::FontOptions(11.0f)));
    label.setColour(Label::textColourId, juce::Colour(0xffd0d6e0));
    label.setJustificationType(Justification::centredLeft);
}
} // namespace

//==============================================================================
class LfpLatencyStimulusPanel::VoltageGaugeSlider : public Component,
                                                    public SettableTooltipClient
{
public:
    VoltageGaugeSlider()
    {
        setTooltip("Drag or scroll to adjust stimulus voltage within [Min, Max]");
    }

    void setValues(float curV, float minV, float maxV, bool capLocked)
    {
        if (std::abs(curV - currentV) > 1e-4f ||
            std::abs(minV - rangeMinV) > 1e-4f ||
            std::abs(maxV - rangeMaxV) > 1e-4f ||
            capLocked != isCapLocked)
        {
            currentV = curV;
            rangeMinV = minV;
            rangeMaxV = maxV;
            isCapLocked = capLocked;
            repaint();
        }
    }

    std::function<void(float, bool)> onValueDragged;

    void paint(Graphics &g) override
    {
        const auto bounds = getLocalBounds().toFloat();
        constexpr float padX = 8.0f;
        const float trackX = padX;
        const float trackW = std::max(10.0f, bounds.getWidth() - 2.0f * padX);
        const float trackY = 6.0f;
        const float trackH = 10.0f;

        auto voltageToX = [trackX, trackW](float v) -> float
        {
            const float norm = std::clamp((v - kAbsoluteMinVoltage) / (kAbsoluteMaxVoltage - kAbsoluteMinVoltage), 0.0f, 1.0f);
            return trackX + norm * trackW;
        };

        const Rectangle<float> trackRect(trackX, trackY, trackW, trackH);

        // Base recessed track
        g.setColour(juce::Colour(0xff22252c));
        g.fillRoundedRectangle(trackRect, 4.0f);

        // High-voltage zone (> 4.0 V) subtle tint
        const float capX = voltageToX(kHighVoltageCap);
        const Rectangle<float> highZoneRect(capX, trackY, (trackX + trackW) - capX, trackH);
        g.setColour(isCapLocked ? juce::Colour(0x33e57373) : juce::Colour(0x44ffb74d));
        g.fillRoundedRectangle(highZoneRect, 3.0f);

        // Active [Min, Max] operating band
        const float minX = voltageToX(rangeMinV);
        const float effectiveMax = isCapLocked ? std::min(rangeMaxV, kHighVoltageCap) : rangeMaxV;
        const float maxX = voltageToX(std::max(rangeMinV, effectiveMax));
        if (maxX > minX)
        {
            g.setColour(juce::Colour(0xff33475e));
            g.fillRoundedRectangle(Rectangle<float>(minX, trackY + 1.0f, maxX - minX, trackH - 2.0f), 3.0f);
        }

        // Filled bar from Min to Current
        const float curX = voltageToX(currentV);
        if (curX > minX)
        {
            const juce::Colour fillCol = (currentV > kHighVoltageCap) ? juce::Colour(0xfff59e0b) : juce::Colour(0xff5b9bd5);
            g.setColour(fillCol);
            g.fillRoundedRectangle(Rectangle<float>(minX, trackY + 1.0f, curX - minX, trackH - 2.0f), 3.0f);
        }

        // Track outline
        g.setColour(juce::Colour(0xff4a4f59));
        g.drawRoundedRectangle(trackRect, 4.0f, 1.0f);

        // 4.0 V safety cap marker line
        g.setColour(isCapLocked ? juce::Colour(0xffe57373) : juce::Colour(0xffffb74d));
        g.drawLine(capX, trackY - 2.0f, capX, trackY + trackH + 2.0f, 1.5f);

        // Min & Max bracket ticks
        const float rawMaxX = voltageToX(rangeMaxV);
        g.setColour(juce::Colour(0xff9fc5e8));
        g.drawLine(minX, trackY - 2.0f, minX, trackY + trackH + 2.0f, 1.5f);
        g.drawLine(rawMaxX, trackY - 2.0f, rawMaxX, trackY + trackH + 2.0f, 1.5f);

        // Draggable thumb at Current
        const float thumbRadius = isDragging ? 6.5f : 5.5f;
        const float thumbCY = trackY + trackH * 0.5f;
        g.setColour(juce::Colour(0xff181b20));
        g.fillEllipse(curX - thumbRadius - 1.0f, thumbCY - thumbRadius - 1.0f, (thumbRadius + 1.0f) * 2.0f, (thumbRadius + 1.0f) * 2.0f);
        g.setColour((currentV > kHighVoltageCap) ? juce::Colour(0xffffd166) : juce::Colour(0xffe8ecf2));
        g.fillEllipse(curX - thumbRadius, thumbCY - thumbRadius, thumbRadius * 2.0f, thumbRadius * 2.0f);

        // Scale ticks and labels (0, 2, 4, 6, 8, 10)
        g.setFont(juce::Font(juce::FontOptions(9.5f)));
        for (int v = 0; v <= 10; v += 2)
        {
            const float x = voltageToX(static_cast<float>(v));
            g.setColour(v == 4 ? juce::Colour(0xffffb74d) : juce::Colour(0xff8e96a6));
            g.drawLine(x, trackY + trackH + 2.0f, x, trackY + trackH + 5.0f, 1.0f);
            g.drawText(String(v) + (v == 10 ? "V" : ""),
                       static_cast<int>(x - 12.0f),
                       static_cast<int>(trackY + trackH + 5.0f),
                       24,
                       11,
                       Justification::centred,
                       false);
        }
    }

    void mouseDown(const MouseEvent &e) override
    {
        isDragging = true;
        lastNotifyTimeMs = 0;
        updateFromMouseX(e.position.x, true);
        repaint();
    }

    void mouseDrag(const MouseEvent &e) override
    {
        const int64 nowMs = Time::getMillisecondCounter();
        const bool shouldNotifyHardware = (nowMs - lastNotifyTimeMs) >= 50;
        updateFromMouseX(e.position.x, shouldNotifyHardware);
        if (shouldNotifyHardware)
        {
            lastNotifyTimeMs = nowMs;
        }
    }

    void mouseUp(const MouseEvent &e) override
    {
        isDragging = false;
        updateFromMouseX(e.position.x, true);
        if (onDragFinished)
        {
            onDragFinished();
        }
        repaint();
    }

    void mouseWheelMove(const MouseEvent &e, const MouseWheelDetails &wheel) override
    {
        const float dir = (wheel.deltaY >= 0.0f ? 1.0f : -1.0f) * (wheel.isReversed ? -1.0f : 1.0f);
        const float step = e.mods.isShiftDown() ? 0.01f : 0.05f;
        const float effectiveMax = isCapLocked ? std::min(rangeMaxV, kHighVoltageCap) : rangeMaxV;
        const float nextV = std::clamp(currentV + dir * step, rangeMinV, std::max(rangeMinV, effectiveMax));
        if (std::abs(nextV - currentV) > 1e-4f)
        {
            currentV = nextV;
            if (onValueDragged)
            {
                onValueDragged(currentV, true);
            }
            if (onDragFinished)
            {
                onDragFinished();
            }
            repaint();
        }
    }

    std::function<void()> onDragFinished;

private:
    void updateFromMouseX(float mouseX, bool notifyHardware)
    {
        constexpr float padX = 8.0f;
        const float trackW = std::max(10.0f, static_cast<float>(getWidth()) - 2.0f * padX);
        const float norm = std::clamp((mouseX - padX) / trackW, 0.0f, 1.0f);
        const float rawV = kAbsoluteMinVoltage + norm * (kAbsoluteMaxVoltage - kAbsoluteMinVoltage);
        const float snappedV = std::round(rawV * 100.0f) / 100.0f;
        const float effectiveMax = isCapLocked ? std::min(rangeMaxV, kHighVoltageCap) : rangeMaxV;
        const float clampedV = std::clamp(snappedV, rangeMinV, std::max(rangeMinV, effectiveMax));

        if (std::abs(clampedV - currentV) > 1e-4f || notifyHardware)
        {
            currentV = clampedV;
            if (onValueDragged)
            {
                onValueDragged(currentV, notifyHardware);
            }
            repaint();
        }
    }

    float currentV = 0.0f;
    float rangeMinV = 0.5f;
    float rangeMaxV = 10.0f;
    bool isCapLocked = true;
    bool isDragging = false;
    int64 lastNotifyTimeMs = 0;
};

//==============================================================================
LfpLatencyStimulusPanel::LfpLatencyStimulusPanel()
{
    capToggleButton = std::make_unique<TextButton>("4V Cap");
    capToggleButton->addListener(this);
    updateCapButtonAppearance();
    addAndMakeVisible(capToggleButton.get());

    zeroVoltageButton = std::make_unique<TextButton>("0 V");
    zeroVoltageButton->setColour(TextButton::buttonColourId, juce::Colour(0xff6e2c2c));
    zeroVoltageButton->setColour(TextButton::textColourOffId, juce::Colour(0xffe8ecf2));
    zeroVoltageButton->setTooltip("Immediately set stimulus voltage to 0.00 V");
    zeroVoltageButton->addListener(this);
    addAndMakeVisible(zeroVoltageButton.get());

    currentVoltageLabel = std::make_unique<Label>("CurrentVoltageLabel", "0.00 V");
    styleEditableVoltagePill(*currentVoltageLabel,
                             "Double-click to type an exact stimulus voltage (V)",
                             true,
                             13.5f);
    currentVoltageLabel->addListener(this);
    addAndMakeVisible(currentVoltageLabel.get());

    nudgeDownButton = std::make_unique<TextButton>("-");
    nudgeDownButton->setColour(TextButton::buttonColourId, juce::Colour(0xff3c4452));
    nudgeDownButton->setColour(TextButton::textColourOffId, juce::Colour(0xffe8ecf2));
    nudgeDownButton->setTooltip("Decrease stimulus voltage by 0.05 V (Shift: 0.01 V)");
    nudgeDownButton->addListener(this);
    addAndMakeVisible(nudgeDownButton.get());

    nudgeUpButton = std::make_unique<TextButton>("+");
    nudgeUpButton->setColour(TextButton::buttonColourId, juce::Colour(0xff3c4452));
    nudgeUpButton->setColour(TextButton::textColourOffId, juce::Colour(0xffe8ecf2));
    nudgeUpButton->setTooltip("Increase stimulus voltage by 0.05 V (Shift: 0.01 V)");
    nudgeUpButton->addListener(this);
    addAndMakeVisible(nudgeUpButton.get());

    voltageGauge = std::make_unique<VoltageGaugeSlider>();
    voltageGauge->onValueDragged = [this](float newV, bool notifyHardware)
    {
        currentVoltage = newV;
        updateVoltageDisplays();
        if (notifyHardware && onVoltageChanged)
        {
            onVoltageChanged(currentVoltage, minVoltage, maxVoltage);
        }
    };
    voltageGauge->onDragFinished = [this]()
    {
        if (onVoltageChanged)
        {
            onVoltageChanged(currentVoltage, minVoltage, maxVoltage);
        }
        if (onInteractionFinished)
        {
            onInteractionFinished();
        }
    };
    addAndMakeVisible(voltageGauge.get());

    minCaptionLabel = std::make_unique<Label>("MinCaption", "Min");
    minCaptionLabel->setFont(juce::Font(juce::FontOptions(11.0f)));
    minCaptionLabel->setColour(Label::textColourId, juce::Colour(0xffa8b0bf));
    minCaptionLabel->setJustificationType(Justification::centredLeft);
    addAndMakeVisible(minCaptionLabel.get());

    minVoltageLabel = std::make_unique<Label>("MinVoltageLabel", "0.50 V");
    styleEditableVoltagePill(*minVoltageLabel,
                             "Double-click to edit minimum stimulus voltage (0.00 - 10.00 V)",
                             false,
                             11.5f);
    minVoltageLabel->addListener(this);
    addAndMakeVisible(minVoltageLabel.get());

    maxCaptionLabel = std::make_unique<Label>("MaxCaption", "Max");
    maxCaptionLabel->setFont(juce::Font(juce::FontOptions(11.0f)));
    maxCaptionLabel->setColour(Label::textColourId, juce::Colour(0xffa8b0bf));
    maxCaptionLabel->setJustificationType(Justification::centredLeft);
    addAndMakeVisible(maxCaptionLabel.get());

    maxVoltageLabel = std::make_unique<Label>("MaxVoltageLabel", "10.00 V");
    styleEditableVoltagePill(*maxVoltageLabel,
                             "Double-click to edit maximum stimulus voltage (0.00 - 10.00 V)",
                             false,
                             11.5f);
    maxVoltageLabel->addListener(this);
    addAndMakeVisible(maxVoltageLabel.get());

    linkRatesButton = std::make_unique<TextButton>("Linked");
    linkRatesButton->addListener(this);
    updateLinkButtonAppearance();
    addAndMakeVisible(linkRatesButton.get());

    linkedRateLabel = std::make_unique<Label>("LinkedRateLabel");
    linkedRateSlider = std::make_unique<Slider>("LinkedTrackStep");
    configureStepRateSlider(*linkedRateSlider,
                            *linkedRateLabel,
                            "+/- Step",
                            "+/-",
                            "Linked voltage step size for both increase and decrease during auto-tracking",
                            this);
    linkedRateSlider->setValue(increaseRate, dontSendNotification);
    addAndMakeVisible(linkedRateLabel.get());
    addAndMakeVisible(linkedRateSlider.get());

    increaseRateLabel = std::make_unique<Label>("IncreaseRateLabel");
    increaseRateSlider = std::make_unique<Slider>("IncreaseTrackStep");
    configureStepRateSlider(*increaseRateSlider,
                            *increaseRateLabel,
                            "Inc (+)",
                            "+",
                            "Voltage increase step when spike is missed during auto-tracking",
                            this);
    increaseRateSlider->setValue(increaseRate, dontSendNotification);
    addAndMakeVisible(increaseRateLabel.get());
    addAndMakeVisible(increaseRateSlider.get());

    decreaseRateLabel = std::make_unique<Label>("DecreaseRateLabel");
    decreaseRateSlider = std::make_unique<Slider>("DecreaseTrackStep");
    configureStepRateSlider(*decreaseRateSlider,
                            *decreaseRateLabel,
                            "Dec (-)",
                            "-",
                            "Voltage decrease step when spike is detected during auto-tracking",
                            this);
    decreaseRateSlider->setValue(decreaseRate, dontSendNotification);
    addAndMakeVisible(decreaseRateLabel.get());
    addAndMakeVisible(decreaseRateSlider.get());

    updateTrackSliderVisibility();
    updateVoltageDisplays();
}

LfpLatencyStimulusPanel::~LfpLatencyStimulusPanel()
{
    if (linkedRateSlider != nullptr)
        linkedRateSlider->removeListener(this);
    if (increaseRateSlider != nullptr)
        increaseRateSlider->removeListener(this);
    if (decreaseRateSlider != nullptr)
        decreaseRateSlider->removeListener(this);
}

int LfpLatencyStimulusPanel::getPreferredHeight() const
{
    return trackRatesLinked ? 186 : 212;
}

float LfpLatencyStimulusPanel::getEffectiveMaxVoltage() const
{
    return voltageCapLocked ? std::min(maxVoltage, kHighVoltageCap) : maxVoltage;
}

void LfpLatencyStimulusPanel::updateCapButtonAppearance()
{
    if (capToggleButton == nullptr)
    {
        return;
    }

    if (voltageCapLocked)
    {
        capToggleButton->setButtonText("4V Cap");
        capToggleButton->setColour(TextButton::buttonColourId, juce::Colour(0xff344459));
        capToggleButton->setColour(TextButton::textColourOffId, juce::Colour(0xffe8ecf2));
        capToggleButton->setTooltip("Safety cap active (<= 4.0 V). Click to unlock up to 10.0 V.");
    }
    else
    {
        capToggleButton->setButtonText(">4V On");
        capToggleButton->setColour(TextButton::buttonColourId, juce::Colour(0xff8a5a19));
        capToggleButton->setColour(TextButton::textColourOffId, juce::Colours::white);
        capToggleButton->setTooltip("High-voltage output (> 4.0 V) unlocked. Click to re-enable 4.0 V cap.");
    }
}

void LfpLatencyStimulusPanel::updateLinkButtonAppearance()
{
    if (linkRatesButton == nullptr)
    {
        return;
    }

    if (trackRatesLinked)
    {
        linkRatesButton->setButtonText("Linked");
        linkRatesButton->setColour(TextButton::buttonColourId, juce::Colour(0xff2f4a63));
        linkRatesButton->setColour(TextButton::textColourOffId, juce::Colour(0xffe8ecf2));
        linkRatesButton->setTooltip("Increase and decrease step sizes are linked. Click to unlink.");
    }
    else
    {
        linkRatesButton->setButtonText("Unlinked");
        linkRatesButton->setColour(TextButton::buttonColourId, juce::Colour(0xff3c4452));
        linkRatesButton->setColour(TextButton::textColourOffId, juce::Colour(0xffd0d6e0));
        linkRatesButton->setTooltip("Increase and decrease step sizes are independent. Click to link.");
    }
}

void LfpLatencyStimulusPanel::updateTrackSliderVisibility()
{
    const bool linked = trackRatesLinked;
    linkedRateLabel->setVisible(linked);
    linkedRateSlider->setVisible(linked);

    increaseRateLabel->setVisible(!linked);
    increaseRateSlider->setVisible(!linked);
    decreaseRateLabel->setVisible(!linked);
    decreaseRateSlider->setVisible(!linked);
}

void LfpLatencyStimulusPanel::updateVoltageDisplays()
{
    if (currentVoltageLabel != nullptr && !currentVoltageLabel->isBeingEdited())
    {
        currentVoltageLabel->setText(String(currentVoltage, 2) + " V", dontSendNotification);
        currentVoltageLabel->setColour(Label::textColourId,
                                       currentVoltage > kHighVoltageCap ? juce::Colour(0xffffb74d) : juce::Colour(0xffe8ecf2));
    }

    if (minVoltageLabel != nullptr && !minVoltageLabel->isBeingEdited())
    {
        minVoltageLabel->setText(String(minVoltage, 2) + " V", dontSendNotification);
    }

    if (maxVoltageLabel != nullptr && !maxVoltageLabel->isBeingEdited())
    {
        maxVoltageLabel->setText(String(maxVoltage, 2) + " V", dontSendNotification);
    }

    if (voltageGauge != nullptr)
    {
        voltageGauge->setValues(currentVoltage, minVoltage, maxVoltage, voltageCapLocked);
    }
}

void LfpLatencyStimulusPanel::setVoltageState(float curV, float minV, float maxV, bool allowUnlockIfAboveCap)
{
    const float safeMin = std::clamp(std::isfinite(minV) ? minV : 0.5f, kAbsoluteMinVoltage, kAbsoluteMaxVoltage);
    const float safeMax = std::clamp(std::isfinite(maxV) ? maxV : 10.0f, safeMin, kAbsoluteMaxVoltage);
    const float safeCur = std::clamp(std::isfinite(curV) ? curV : safeMin, safeMin, safeMax);

    if (allowUnlockIfAboveCap && safeCur > kHighVoltageCap && voltageCapLocked)
    {
        voltageCapLocked = false;
        updateCapButtonAppearance();
    }

    minVoltage = safeMin;
    maxVoltage = safeMax;
    currentVoltage = safeCur;
    updateVoltageDisplays();
}

void LfpLatencyStimulusPanel::setTrackingRates(float incRate, float decRate, bool allowAutoUnlink)
{
    const float safeInc = std::clamp(std::isfinite(incRate) ? incRate : 0.01f, 0.0f, 0.10f);
    const float safeDec = std::clamp(std::isfinite(decRate) ? decRate : 0.01f, 0.0f, 0.10f);

    increaseRate = safeInc;
    decreaseRate = safeDec;

    if (allowAutoUnlink && std::abs(increaseRate - decreaseRate) > 1e-4f && trackRatesLinked)
    {
        trackRatesLinked = false;
        updateLinkButtonAppearance();
        updateTrackSliderVisibility();
        resized();
        if (onPreferredHeightChanged)
        {
            onPreferredHeightChanged();
        }
    }

    if (linkedRateSlider != nullptr)
    {
        linkedRateSlider->setValue(increaseRate, dontSendNotification);
    }
    if (increaseRateSlider != nullptr)
    {
        increaseRateSlider->setValue(increaseRate, dontSendNotification);
    }
    if (decreaseRateSlider != nullptr)
    {
        decreaseRateSlider->setValue(decreaseRate, dontSendNotification);
    }
}

void LfpLatencyStimulusPanel::setTrackingActive(bool isTracking)
{
    if (trackingActive != isTracking)
    {
        trackingActive = isTracking;
        repaint();
    }
}

void LfpLatencyStimulusPanel::applyVoltageChange(float newCurrent, float newMin, float newMax, bool commitSave)
{
    minVoltage = std::clamp(newMin, kAbsoluteMinVoltage, kAbsoluteMaxVoltage);
    maxVoltage = std::clamp(newMax, minVoltage, kAbsoluteMaxVoltage);

    const float effectiveMax = getEffectiveMaxVoltage();
    currentVoltage = std::clamp(newCurrent, minVoltage, std::max(minVoltage, effectiveMax));

    updateVoltageDisplays();

    if (onVoltageChanged)
    {
        onVoltageChanged(currentVoltage, minVoltage, maxVoltage);
    }
    if (commitSave && onInteractionFinished)
    {
        onInteractionFinished();
    }
}

void LfpLatencyStimulusPanel::paint(Graphics &g)
{
    const auto bounds = getLocalBounds().toFloat();
    g.setColour(juce::Colour(0xff343840));
    g.fillRoundedRectangle(bounds, 4.0f);
    g.setColour(juce::Colour(0xff4a4f59));
    g.drawRoundedRectangle(bounds.reduced(0.5f), 4.0f, 1.0f);

    // Header title
    g.setColour(juce::Colour(0xffe8ecf2));
    g.setFont(juce::Font(juce::FontOptions(12.0f)).boldened());
    g.drawText("Stimulus Intensity", headerTitleBounds, Justification::centredLeft, true);

    // Manual / Auto tracking mode badge
    const auto badgeRect = modeBadgeBounds.toFloat();
    g.setColour(trackingActive ? juce::Colour(0xff1e3a4c) : juce::Colour(0xff262930));
    g.fillRoundedRectangle(badgeRect, 3.0f);
    g.setColour(trackingActive ? juce::Colour(0xff4fc3f7).withAlpha(0.75f) : juce::Colour(0xff4a4f59));
    g.drawRoundedRectangle(badgeRect.reduced(0.5f), 3.0f, 1.0f);
    g.setColour(trackingActive ? juce::Colour(0xff8fd3ff) : juce::Colour(0xff9aa3b2));
    g.setFont(juce::Font(juce::FontOptions(10.0f)));
    g.drawText(trackingActive ? "Auto" : "Manual", modeBadgeBounds, Justification::centred, false);

    // Divider before Auto-Track Step section
    if (trackDividerY > 0)
    {
        g.setColour(juce::Colour(0xff444954));
        g.drawHorizontalLine(trackDividerY, 8.0f, static_cast<float>(getWidth() - 8));
    }

    // Auto-Track Step sub-header
    g.setColour(juce::Colour(0xffd0d6e0));
    g.setFont(juce::Font(juce::FontOptions(11.0f)).boldened());
    g.drawText("Auto-Track Step", trackHeaderBounds, Justification::centredLeft, true);
}

void LfpLatencyStimulusPanel::resized()
{
    auto area = getLocalBounds().reduced(8, 6);

    // Row 1: Title + Mode badge + 4V Cap + 0 V Stop
    auto headerRow = area.removeFromTop(20);
    zeroVoltageButton->setBounds(headerRow.removeFromRight(34));
    headerRow.removeFromRight(4);
    capToggleButton->setBounds(headerRow.removeFromRight(52));
    headerRow.removeFromRight(4);
    modeBadgeBounds = headerRow.removeFromRight(44).reduced(0, 1);
    headerRow.removeFromRight(4);
    headerTitleBounds = headerRow;

    area.removeFromTop(6);

    // Row 2: Current voltage pill + quick nudge buttons
    auto currentRow = area.removeFromTop(24);
    nudgeUpButton->setBounds(currentRow.removeFromRight(28));
    currentRow.removeFromRight(4);
    nudgeDownButton->setBounds(currentRow.removeFromRight(28));
    currentRow.removeFromRight(6);
    currentVoltageLabel->setBounds(currentRow);

    area.removeFromTop(4);

    // Row 3: Visual voltage gauge (0 - 10 V)
    voltageGauge->setBounds(area.removeFromTop(34));

    area.removeFromTop(4);

    // Row 4: Min & Max (double-click to edit)
    auto boundsRow = area.removeFromTop(22);
    const int halfW = (boundsRow.getWidth() - 8) / 2;
    auto minGroup = boundsRow.removeFromLeft(halfW);
    boundsRow.removeFromLeft(8);
    auto maxGroup = boundsRow;

    minCaptionLabel->setBounds(minGroup.removeFromLeft(28));
    minVoltageLabel->setBounds(minGroup);

    maxCaptionLabel->setBounds(maxGroup.removeFromLeft(30));
    maxVoltageLabel->setBounds(maxGroup);

    area.removeFromTop(8);
    trackDividerY = area.getY() - 4;

    // Row 5: Auto-Track Step header + Linked/Unlinked toggle
    auto trackHeaderRow = area.removeFromTop(20);
    linkRatesButton->setBounds(trackHeaderRow.removeFromRight(62));
    trackHeaderRow.removeFromRight(4);
    trackHeaderBounds = trackHeaderRow;

    area.removeFromTop(4);

    // Row 6 (and optional Row 7): Step rate slider(s)
    constexpr int sliderRowH = 22;
    constexpr int labelW = 54;
    if (trackRatesLinked)
    {
        auto row = area.removeFromTop(sliderRowH);
        linkedRateLabel->setBounds(row.removeFromLeft(labelW));
        linkedRateSlider->setBounds(row);
    }
    else
    {
        auto incRow = area.removeFromTop(sliderRowH);
        increaseRateLabel->setBounds(incRow.removeFromLeft(labelW));
        increaseRateSlider->setBounds(incRow);

        area.removeFromTop(4);

        auto decRow = area.removeFromTop(sliderRowH);
        decreaseRateLabel->setBounds(decRow.removeFromLeft(labelW));
        decreaseRateSlider->setBounds(decRow);
    }
}

void LfpLatencyStimulusPanel::sliderValueChanged(Slider *slider)
{
    if (slider == linkedRateSlider.get())
    {
        const float rate = std::clamp(static_cast<float>(linkedRateSlider->getValue()), 0.0f, 0.10f);
        increaseRate = rate;
        decreaseRate = rate;
        increaseRateSlider->setValue(rate, dontSendNotification);
        decreaseRateSlider->setValue(rate, dontSendNotification);
        if (onTrackingRatesChanged)
        {
            onTrackingRatesChanged(increaseRate, decreaseRate);
        }
    }
    else if (slider == increaseRateSlider.get())
    {
        increaseRate = std::clamp(static_cast<float>(increaseRateSlider->getValue()), 0.0f, 0.10f);
        linkedRateSlider->setValue(increaseRate, dontSendNotification);
        if (onTrackingRatesChanged)
        {
            onTrackingRatesChanged(increaseRate, decreaseRate);
        }
    }
    else if (slider == decreaseRateSlider.get())
    {
        decreaseRate = std::clamp(static_cast<float>(decreaseRateSlider->getValue()), 0.0f, 0.10f);
        if (onTrackingRatesChanged)
        {
            onTrackingRatesChanged(increaseRate, decreaseRate);
        }
    }
}

void LfpLatencyStimulusPanel::sliderDragEnded(Slider * /*slider*/)
{
    if (onInteractionFinished)
    {
        onInteractionFinished();
    }
}

void LfpLatencyStimulusPanel::buttonClicked(Button *button)
{
    if (button == capToggleButton.get())
    {
        if (voltageCapLocked)
        {
            const bool approved = AlertWindow::showOkCancelBox(
                AlertWindow::WarningIcon,
                "Unlock High Voltage (> 4.0 V)",
                "Allow stimulus voltage above 4.0 V (up to " + String(maxVoltage, 2) + " V)?",
                "Unlock",
                "Keep 4 V Cap");
            if (approved)
            {
                voltageCapLocked = false;
                updateCapButtonAppearance();
                updateVoltageDisplays();
            }
        }
        else
        {
            voltageCapLocked = true;
            updateCapButtonAppearance();
            if (currentVoltage > kHighVoltageCap)
            {
                applyVoltageChange(kHighVoltageCap, minVoltage, maxVoltage, true);
            }
            else
            {
                updateVoltageDisplays();
            }
        }
    }
    else if (button == zeroVoltageButton.get())
    {
        applyVoltageChange(0.0f, 0.0f, maxVoltage, true);
    }
    else if (button == nudgeDownButton.get() || button == nudgeUpButton.get())
    {
        const float step = ModifierKeys::getCurrentModifiers().isShiftDown() ? 0.01f : 0.05f;
        const float delta = (button == nudgeUpButton.get()) ? step : -step;
        applyVoltageChange(currentVoltage + delta, minVoltage, maxVoltage, true);
    }
    else if (button == linkRatesButton.get())
    {
        trackRatesLinked = !trackRatesLinked;
        if (trackRatesLinked)
        {
            decreaseRate = increaseRate;
            linkedRateSlider->setValue(increaseRate, dontSendNotification);
            decreaseRateSlider->setValue(decreaseRate, dontSendNotification);
            if (onTrackingRatesChanged)
            {
                onTrackingRatesChanged(increaseRate, decreaseRate);
            }
            if (onInteractionFinished)
            {
                onInteractionFinished();
            }
        }
        updateLinkButtonAppearance();
        updateTrackSliderVisibility();
        resized();
        if (onPreferredHeightChanged)
        {
            onPreferredHeightChanged();
        }
        repaint();
    }
}

void LfpLatencyStimulusPanel::labelTextChanged(Label *labelThatHasChanged)
{
    float parsed = 0.0f;
    if (labelThatHasChanged == minVoltageLabel.get())
    {
        if (parseVoltageText(minVoltageLabel->getText(), parsed))
        {
            const float clampedMin = std::clamp(parsed, kAbsoluteMinVoltage, maxVoltage);
            applyVoltageChange(currentVoltage, clampedMin, maxVoltage, true);
        }
        else
        {
            updateVoltageDisplays();
        }
    }
    else if (labelThatHasChanged == maxVoltageLabel.get())
    {
        if (parseVoltageText(maxVoltageLabel->getText(), parsed))
        {
            const float clampedMax = std::clamp(parsed, minVoltage, kAbsoluteMaxVoltage);
            applyVoltageChange(currentVoltage, minVoltage, clampedMax, true);
        }
        else
        {
            updateVoltageDisplays();
        }
    }
    else if (labelThatHasChanged == currentVoltageLabel.get())
    {
        if (parseVoltageText(currentVoltageLabel->getText(), parsed))
        {
            const float clampedInRange = std::clamp(parsed, minVoltage, maxVoltage);
            if (clampedInRange > kHighVoltageCap && voltageCapLocked)
            {
                const bool approved = AlertWindow::showOkCancelBox(
                    AlertWindow::WarningIcon,
                    "Unlock High Voltage (> 4.0 V)",
                    "Set stimulus voltage to " + String(clampedInRange, 2) + " V (above 4.0 V cap)?",
                    "Yes, Unlock",
                    "Cancel");
                if (approved)
                {
                    voltageCapLocked = false;
                    updateCapButtonAppearance();
                    applyVoltageChange(clampedInRange, minVoltage, maxVoltage, true);
                }
                else
                {
                    updateVoltageDisplays();
                }
            }
            else
            {
                applyVoltageChange(clampedInRange, minVoltage, maxVoltage, true);
            }
        }
        else
        {
            updateVoltageDisplays();
        }
    }
}
