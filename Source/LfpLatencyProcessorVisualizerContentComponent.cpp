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
#include "APTrackColours.h"
#include <cmath>
#include <exception>
#include <iomanip>
#include <sstream>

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
        const float sliderRadius = static_cast<float>(getSliderThumbRadius(slider) - 2);
        const float xf = static_cast<float>(x);
        const float yf = static_cast<float>(y);
        const float wf = static_cast<float>(width);
        const float hf = static_cast<float>(height);

        const Colour trackColour(slider.findColour(Slider::trackColourId));
        const Colour gradCol1(trackColour.overlaidWith(Colours::lightgrey.withAlpha(slider.isEnabled() ? 0.25f : 0.13f)));
        const Colour gradCol2(trackColour.overlaidWith(Colour(0x14000000)));
        Path indent;

        if (slider.isHorizontal())
        {
            const float iy = yf + hf * 0.5f - sliderRadius * 0.5f;
            const float ih = sliderRadius;

            g.setGradientFill(ColourGradient(gradCol1, 0.0f, iy,
                                             gradCol2, 0.0f, iy + ih, false));

            indent.addRoundedRectangle(xf - sliderRadius * 0.5f, iy,
                                       wf + sliderRadius, ih,
                                       5.0f);
        }
        else
        {
            const float ix = xf + wf * 0.5f - sliderRadius * 0.5f;
            const float iw = sliderRadius;

            g.setGradientFill(ColourGradient(gradCol1, ix, 0.0f,
                                             gradCol2, ix + iw, 0.0f, false));

            indent.addRoundedRectangle(ix, yf - sliderRadius * 0.5f,
                                       iw, hf + sliderRadius,
                                       5.0f);
        }

        g.fillPath(indent);

        g.setColour(Colour(0x4c000000));
        g.strokePath(indent, PathStrokeType(0.5f));
    }
};

namespace
{
class DarkCardComponent : public juce::Component
{
public:
    explicit DarkCardComponent(const juce::String &name = {})
        : juce::Component(name)
    {
    }

    void paint(juce::Graphics &g) override
    {
        const auto bounds = getLocalBounds().toFloat();
        g.setColour(juce::Colour(0xff343840));
        g.fillRoundedRectangle(bounds, 4.0f);
        g.setColour(juce::Colour(0xff4a4f59));
        g.drawRoundedRectangle(bounds.reduced(0.5f), 4.0f, 1.0f);
    }
};

void styleDarkComboBox(ComboBox &cb)
{
    cb.setColour(ComboBox::backgroundColourId, juce::Colour(0xff262930));
    cb.setColour(ComboBox::textColourId, juce::Colour(0xffe8ecf2));
    cb.setColour(ComboBox::outlineColourId, juce::Colour(0xff4a4f59));
    cb.setColour(ComboBox::arrowColourId, juce::Colour(0xffc8cdd6));
}

void styleDarkTextEditor(TextEditor &ed)
{
    ed.setColour(TextEditor::backgroundColourId, juce::Colour(0xff262930));
    ed.setColour(TextEditor::textColourId, juce::Colour(0xffe8ecf2));
    ed.setColour(TextEditor::outlineColourId, juce::Colour(0xff4a4f59));
    ed.setColour(TextEditor::focusedOutlineColourId, juce::Colour(0xff6b8afd));
    ed.setColour(TextEditor::highlightColourId, juce::Colour(0xff3d6fa5));
}

class AuxChannelsConfigComponent : public DarkCardComponent
{
public:
    AuxChannelsConfigComponent(LfpLatencyProcessor *proc, std::function<void()> onChangedCb)
        : DarkCardComponent("AuxChannelsConfig"),
          processor(proc),
          onChanged(std::move(onChangedCb))
    {
        titleLabel = std::make_unique<Label>("AuxTitle", "Aux Channels (at Stimulation)");
        titleLabel->setFont(juce::Font(juce::FontOptions(12.5f, juce::Font::bold)));
        titleLabel->setColour(Label::textColourId, juce::Colour(0xffe8ecf2));
        addAndMakeVisible(titleLabel.get());

        showBarToggle = std::make_unique<ToggleButton>("Show bar");
        showBarToggle->setColour(ToggleButton::textColourId, juce::Colour(0xffd0d6e0));
        showBarToggle->setToggleState(processor ? processor->getShowAuxChannelBar() : true, juce::dontSendNotification);
        showBarToggle->onClick = [this]()
        {
            if (processor != nullptr)
            {
                processor->setShowAuxChannelBar(showBarToggle->getToggleState());
                notifyChanged();
            }
        };
        addAndMakeVisible(showBarToggle.get());

        addButton = std::make_unique<TextButton>("+ Add");
        addButton->setColour(TextButton::buttonColourId, juce::Colour(0xff2f4a37));
        addButton->setColour(TextButton::textColourOffId, juce::Colour(0xffe8ecf2));
        addButton->onClick = [this]()
        {
            if (processor == nullptr)
            {
                return;
            }
            AuxChannelConfig cfg;
            cfg.channelIndex = pickDefaultChannelIndex();
            cfg.visible = true;
            cfg.minValue = 0.0f;
            cfg.maxValue = 5.0f;
            cfg.colorMapId = processor->getAuxChannelCount() % 4;
            if (processor->addAuxChannel(cfg) >= 0)
            {
                processor->setShowAuxChannelBar(true);
                showBarToggle->setToggleState(true, juce::dontSendNotification);
                rebuildRows();
                notifyChanged();
            }
        };
        addAndMakeVisible(addButton.get());

        emptyHintLabel = std::make_unique<Label>(
            "EmptyHint",
            "No auxiliary channels configured. Click + Add to display extra channels (e.g. stimulus intensity, thermal probe) below the heatmap.");
        emptyHintLabel->setFont(juce::Font(juce::FontOptions(11.0f)));
        emptyHintLabel->setColour(Label::textColourId, juce::Colour(0xff9aa3b2));
        emptyHintLabel->setJustificationType(juce::Justification::centredLeft);
        addAndMakeVisible(emptyHintLabel.get());

        rebuildRows();
    }

    void paint(juce::Graphics &g) override
    {
        DarkCardComponent::paint(g);

        g.setColour(juce::Colour(0xff4a4f59));
        g.drawHorizontalLine(34, 8.0f, static_cast<float>(getWidth() - 8));

        if (!rows.empty())
        {
            g.setColour(juce::Colour(0xff9aa3b2));
            g.setFont(juce::Font(juce::FontOptions(10.0f)));
            g.drawText("On", 10, 38, 22, 14, juce::Justification::centred, false);
            g.drawText("Channel", 36, 38, 102, 14, juce::Justification::centredLeft, false);
            g.drawText("Label", 142, 38, 66, 14, juce::Justification::centredLeft, false);
            g.drawText("-Offset", 212, 38, 48, 14, juce::Justification::centredLeft, false);
            g.drawText("xMult", 264, 38, 48, 14, juce::Justification::centredLeft, false);
            g.drawText("Unit", 316, 38, 42, 14, juce::Justification::centredLeft, false);
            g.drawText("Min", 362, 38, 48, 14, juce::Justification::centredLeft, false);
            g.drawText("Max", 414, 38, 48, 14, juce::Justification::centredLeft, false);
            g.drawText("Scale", 466, 38, 74, 14, juce::Justification::centredLeft, false);

            g.setColour(juce::Colour(0xff7d8594));
            g.setFont(juce::Font(juce::FontOptions(9.5f)));
            g.drawText("Value = (raw - offset) * mult   |   Min/Max in converted units",
                       10, getHeight() - 18, getWidth() - 20, 14, juce::Justification::centredLeft, false);
        }
    }

    void resized() override
    {
        const int w = getWidth();
        titleLabel->setBounds(10, 7, 250, 22);
        addButton->setBounds(w - 64, 7, 54, 22);
        showBarToggle->setBounds(w - 154, 7, 86, 22);

        if (rows.empty())
        {
            emptyHintLabel->setVisible(true);
            emptyHintLabel->setBounds(12, 42, w - 24, 42);
            return;
        }

        emptyHintLabel->setVisible(false);
        int y = 56;
        for (auto &row : rows)
        {
            row->visibleToggle->setBounds(10, y + 1, 22, 22);
            row->channelCombo->setBounds(36, y, 102, 24);
            row->labelEdit->setBounds(142, y, 66, 24);
            row->offsetEdit->setBounds(212, y, 48, 24);
            row->scaleEdit->setBounds(264, y, 48, 24);
            row->unitsEdit->setBounds(316, y, 42, 24);
            row->minEdit->setBounds(362, y, 48, 24);
            row->maxEdit->setBounds(414, y, 48, 24);
            row->colorCombo->setBounds(466, y, 74, 24);
            row->autoButton->setBounds(544, y, 48, 24);
            row->removeButton->setBounds(596, y, 30, 24);
            y += 30;
        }
    }

private:
    struct RowWidgets
    {
        std::unique_ptr<ToggleButton> visibleToggle;
        std::unique_ptr<ComboBox> channelCombo;
        std::unique_ptr<TextEditor> labelEdit;
        std::unique_ptr<TextEditor> offsetEdit;
        std::unique_ptr<TextEditor> scaleEdit;
        std::unique_ptr<TextEditor> unitsEdit;
        std::unique_ptr<TextEditor> minEdit;
        std::unique_ptr<TextEditor> maxEdit;
        std::unique_ptr<ComboBox> colorCombo;
        std::unique_ptr<TextButton> autoButton;
        std::unique_ptr<TextButton> removeButton;
    };

    int pickDefaultChannelIndex() const
    {
        if (processor == nullptr)
        {
            return 0;
        }
        const int numCh = processor->getTotalContinuousChannels();
        if (numCh <= 0)
        {
            return 0;
        }
        const int dataIdx = processor->getDataChannelIndex();
        const int trigIdx = processor->getTriggerChannelIndex();
        const auto existing = processor->getAuxChannelConfigs();

        auto isUsed = [&](int idx) -> bool
        {
            if (idx == dataIdx || idx == trigIdx)
            {
                return true;
            }
            for (const auto &c : existing)
            {
                if (c.channelIndex == idx)
                {
                    return true;
                }
            }
            return false;
        };

        for (int ch = 0; ch < numCh; ++ch)
        {
            if (!isUsed(ch))
            {
                return ch;
            }
        }
        return 0;
    }

    static juce::String formatScaleEdit(float v)
    {
        if (!std::isfinite(v))
        {
            return "0";
        }
        if (std::abs(v - std::round(v)) < 1e-3f)
        {
            return juce::String(static_cast<int>(std::lround(v)));
        }
        return juce::String(v, 2);
    }

    void commitRow(size_t rowIdx)
    {
        if (processor == nullptr || rowIdx >= rows.size())
        {
            return;
        }
        const auto &r = rows[rowIdx];
        AuxChannelConfig cfg;
        cfg.visible = r->visibleToggle->getToggleState();
        cfg.channelIndex = std::max(0, r->channelCombo->getSelectedId() - 1);
        cfg.label = r->labelEdit->getText().trim();

        const double offD = r->offsetEdit->getText().trim().getDoubleValue();
        const double scaleD = r->scaleEdit->getText().trim().isNotEmpty()
                                  ? r->scaleEdit->getText().trim().getDoubleValue()
                                  : 1.0;
        cfg.offset = std::isfinite(offD) ? static_cast<float>(offD) : 0.0f;
        cfg.scale = (std::isfinite(scaleD) && std::abs(scaleD) >= 1e-9) ? static_cast<float>(scaleD) : 1.0f;
        cfg.units = r->unitsEdit->getText().trim();

        const double minD = r->minEdit->getText().trim().getDoubleValue();
        const double maxD = r->maxEdit->getText().trim().getDoubleValue();
        cfg.minValue = std::isfinite(minD) ? static_cast<float>(minD) : 0.0f;
        cfg.maxValue = std::isfinite(maxD) ? static_cast<float>(maxD) : 5.0f;
        if (cfg.minValue > cfg.maxValue)
        {
            std::swap(cfg.minValue, cfg.maxValue);
        }
        if (std::abs(cfg.maxValue - cfg.minValue) < 1e-6f)
        {
            cfg.maxValue = cfg.minValue + 1.0f;
        }
        cfg.colorMapId = std::max(0, r->colorCombo->getSelectedId() - 1);

        processor->updateAuxChannel(static_cast<int>(rowIdx), cfg);
        r->labelEdit->setTextToShowWhenEmpty(
            processor->getContinuousChannelDisplayName(cfg.channelIndex),
            juce::Colour(0xff7d8594));
        r->offsetEdit->setText(formatScaleEdit(cfg.offset), juce::dontSendNotification);
        r->scaleEdit->setText(formatScaleEdit(cfg.scale), juce::dontSendNotification);
        r->unitsEdit->setText(cfg.units, juce::dontSendNotification);
        r->minEdit->setText(formatScaleEdit(cfg.minValue), juce::dontSendNotification);
        r->maxEdit->setText(formatScaleEdit(cfg.maxValue), juce::dontSendNotification);
        notifyChanged();
    }

    void notifyChanged()
    {
        if (onChanged)
        {
            onChanged();
        }
    }

    void rebuildRows()
    {
        for (auto &row : rows)
        {
            removeChildComponent(row->visibleToggle.get());
            removeChildComponent(row->channelCombo.get());
            removeChildComponent(row->labelEdit.get());
            removeChildComponent(row->offsetEdit.get());
            removeChildComponent(row->scaleEdit.get());
            removeChildComponent(row->unitsEdit.get());
            removeChildComponent(row->minEdit.get());
            removeChildComponent(row->maxEdit.get());
            removeChildComponent(row->colorCombo.get());
            removeChildComponent(row->autoButton.get());
            removeChildComponent(row->removeButton.get());
        }
        rows.clear();

        const auto configs = processor ? processor->getAuxChannelConfigs() : std::vector<AuxChannelConfig>{};
        const int numCh = processor ? processor->getTotalContinuousChannels() : 0;

        for (size_t idx = 0; idx < configs.size(); ++idx)
        {
            const auto &cfg = configs[idx];
            auto row = std::make_unique<RowWidgets>();

            row->visibleToggle = std::make_unique<ToggleButton>("");
            row->visibleToggle->setToggleState(cfg.visible, juce::dontSendNotification);
            row->visibleToggle->onClick = [this, idx]() { commitRow(idx); };
            addAndMakeVisible(row->visibleToggle.get());

            row->channelCombo = std::make_unique<ComboBox>();
            row->channelCombo->setEditableText(false);
            styleDarkComboBox(*row->channelCombo);
            for (int ch = 0; ch < numCh; ++ch)
            {
                const juce::String name = processor->getContinuousChannelDisplayName(ch);
                row->channelCombo->addItem(name, ch + 1);
            }
            if (cfg.channelIndex >= numCh)
            {
                row->channelCombo->addItem("Ch " + juce::String(cfg.channelIndex + 1), cfg.channelIndex + 1);
            }
            row->channelCombo->setSelectedId(cfg.channelIndex + 1, juce::dontSendNotification);
            row->channelCombo->onChange = [this, idx]() { commitRow(idx); };
            addAndMakeVisible(row->channelCombo.get());

            row->labelEdit = std::make_unique<TextEditor>();
            styleDarkTextEditor(*row->labelEdit);
            row->labelEdit->setTextToShowWhenEmpty(
                processor ? processor->getContinuousChannelDisplayName(cfg.channelIndex) : "Label",
                juce::Colour(0xff7d8594));
            row->labelEdit->setText(cfg.label, juce::dontSendNotification);
            row->labelEdit->onReturnKey = [this, idx]() { commitRow(idx); };
            row->labelEdit->onFocusLost = [this, idx]() { commitRow(idx); };
            addAndMakeVisible(row->labelEdit.get());

            row->offsetEdit = std::make_unique<TextEditor>();
            styleDarkTextEditor(*row->offsetEdit);
            row->offsetEdit->setInputRestrictions(12, "0123456789.-+");
            row->offsetEdit->setTooltip("Offset subtracted from raw sample: (raw - offset) * mult");
            row->offsetEdit->setText(formatScaleEdit(cfg.offset), juce::dontSendNotification);
            row->offsetEdit->onReturnKey = [this, idx]() { commitRow(idx); };
            row->offsetEdit->onFocusLost = [this, idx]() { commitRow(idx); };
            addAndMakeVisible(row->offsetEdit.get());

            row->scaleEdit = std::make_unique<TextEditor>();
            styleDarkTextEditor(*row->scaleEdit);
            row->scaleEdit->setInputRestrictions(12, "0123456789.-+");
            row->scaleEdit->setTooltip("Multiplier applied after subtracting offset: (raw - offset) * mult");
            row->scaleEdit->setText(formatScaleEdit(cfg.scale), juce::dontSendNotification);
            row->scaleEdit->onReturnKey = [this, idx]() { commitRow(idx); };
            row->scaleEdit->onFocusLost = [this, idx]() { commitRow(idx); };
            addAndMakeVisible(row->scaleEdit.get());

            row->unitsEdit = std::make_unique<TextEditor>();
            styleDarkTextEditor(*row->unitsEdit);
            row->unitsEdit->setTextToShowWhenEmpty("unit", juce::Colour(0xff7d8594));
            row->unitsEdit->setTooltip("Display unit shown on hover (e.g. C, mA, V)");
            row->unitsEdit->setText(cfg.units, juce::dontSendNotification);
            row->unitsEdit->onReturnKey = [this, idx]() { commitRow(idx); };
            row->unitsEdit->onFocusLost = [this, idx]() { commitRow(idx); };
            addAndMakeVisible(row->unitsEdit.get());

            row->minEdit = std::make_unique<TextEditor>();
            styleDarkTextEditor(*row->minEdit);
            row->minEdit->setInputRestrictions(12, "0123456789.-+");
            row->minEdit->setTooltip("Scale minimum in converted units");
            row->minEdit->setText(formatScaleEdit(cfg.minValue), juce::dontSendNotification);
            row->minEdit->onReturnKey = [this, idx]() { commitRow(idx); };
            row->minEdit->onFocusLost = [this, idx]() { commitRow(idx); };
            addAndMakeVisible(row->minEdit.get());

            row->maxEdit = std::make_unique<TextEditor>();
            styleDarkTextEditor(*row->maxEdit);
            row->maxEdit->setInputRestrictions(12, "0123456789.-+");
            row->maxEdit->setTooltip("Scale maximum in converted units");
            row->maxEdit->setText(formatScaleEdit(cfg.maxValue), juce::dontSendNotification);
            row->maxEdit->onReturnKey = [this, idx]() { commitRow(idx); };
            row->maxEdit->onFocusLost = [this, idx]() { commitRow(idx); };
            addAndMakeVisible(row->maxEdit.get());

            row->colorCombo = std::make_unique<ComboBox>();
            row->colorCombo->setEditableText(false);
            styleDarkComboBox(*row->colorCombo);
            row->colorCombo->addItem("Viridis", 1);
            row->colorCombo->addItem("Inferno", 2);
            row->colorCombo->addItem("Thermal", 3);
            row->colorCombo->addItem("Gray", 4);
            row->colorCombo->setSelectedId(std::clamp(cfg.colorMapId, 0, 3) + 1, juce::dontSendNotification);
            row->colorCombo->onChange = [this, idx]() { commitRow(idx); };
            addAndMakeVisible(row->colorCombo.get());

            row->autoButton = std::make_unique<TextButton>("Auto");
            row->autoButton->setColour(TextButton::buttonColourId, juce::Colour(0xff2c303a));
            row->autoButton->setColour(TextButton::textColourOffId, juce::Colour(0xffe8ecf2));
            row->autoButton->setTooltip("Auto-scale min/max from visible sweeps (in converted units)");
            row->autoButton->onClick = [this, idx]()
            {
                if (processor == nullptr || idx >= rows.size())
                {
                    return;
                }
                commitRow(idx);
                float autoMin = 0.0f;
                float autoMax = 5.0f;
                if (processor->computeAuxChannelAutoScale(static_cast<int>(idx), tracksAmount, autoMin, autoMax))
                {
                    rows[idx]->minEdit->setText(formatScaleEdit(autoMin), juce::dontSendNotification);
                    rows[idx]->maxEdit->setText(formatScaleEdit(autoMax), juce::dontSendNotification);
                    commitRow(idx);
                }
            };
            addAndMakeVisible(row->autoButton.get());

            row->removeButton = std::make_unique<TextButton>("X");
            row->removeButton->setColour(TextButton::buttonColourId, juce::Colour(0xff4a2c30));
            row->removeButton->setColour(TextButton::textColourOffId, juce::Colour(0xfff2c8cc));
            row->removeButton->setTooltip("Remove auxiliary channel");
            row->removeButton->onClick = [this, idx]()
            {
                juce::Component::SafePointer<AuxChannelsConfigComponent> safeThis(this);
                juce::MessageManager::callAsync([safeThis, idx]()
                {
                    if (safeThis == nullptr || safeThis->processor == nullptr)
                    {
                        return;
                    }
                    safeThis->processor->removeAuxChannel(static_cast<int>(idx));
                    safeThis->rebuildRows();
                    safeThis->notifyChanged();
                });
            };
            addAndMakeVisible(row->removeButton.get());

            rows.push_back(std::move(row));
        }

        if (addButton)
        {
            addButton->setEnabled(static_cast<int>(rows.size()) < LfpLatencyProcessor::kMaxAuxChannels);
        }

        const int desiredH = rows.empty() ? 94 : (80 + static_cast<int>(rows.size()) * 30);
        setSize(636, desiredH);
        resized();
        repaint();
    }

    LfpLatencyProcessor *processor = nullptr;
    std::function<void()> onChanged;
    std::unique_ptr<Label> titleLabel;
    std::unique_ptr<ToggleButton> showBarToggle;
    std::unique_ptr<TextButton> addButton;
    std::unique_ptr<Label> emptyHintLabel;
    std::vector<std::unique_ptr<RowWidgets>> rows;
};
} // namespace

//==============================================================================
LfpLatencyProcessorVisualizerContentComponent::LfpLatencyProcessorVisualizerContentComponent(LfpLatencyProcessor *processor_)
    : processor(processor_),
      colorStyle(1),
      searchBoxLocation(150),
      subsamplesPerWindow(60),
      startingSample(0),
      tcon(processor_)
{
    apTrackLookAndFeel = std::make_unique<APTrackLookAndFeel>();

    searchBoxWidth = 100;
    conductionDistance = 100.0f;

    setWantsKeyboardFocus(true);

    stimulusVoltage = 0.0f;
    stimulusVoltageMax = 10.0f;
    stimulusVoltageMin = 0.5f;

    lowImageThreshold = 5.0f;
    highImageThreshold = 80.0f;
    detectionThreshold = 20.0f;

    trackSpike_IncreaseRate = 0.01f;
    trackSpike_DecreaseRate = 0.01f;

    addAndMakeVisible(ppControllerComponent = new ppControllerVisualizer(processor));

    // OPTIONS BUTTON-------------------------------------------------------------------------------------------------------------------------------------------------------------------------------

    colorStyleComboBox = new ComboBox("Color style selector");
    colorStyleComboBox->setEditableText(false);
    colorStyleComboBox->setJustificationType(Justification::centredLeft);
    colorStyleComboBox->setTextWhenNothingSelected(TRANS("WHOT"));
    colorStyleComboBox->addItem("WHOT", kWhot);
    colorStyleComboBox->addItem("BHOT", kBhot);
    colorStyleComboBox->addItem("Gray (Dark)", kGrayDark);
    colorStyleComboBox->addItem("Gray (Light)", kGrayLight);
    colorStyleComboBox->addItem("Waterfall Lines", kLines);
    colorStyleComboBox->addItem("Viridis", kViridis);
    colorStyleComboBox->addItem("Inferno", kInferno);
    colorStyleComboBox->addItem("Inferno + Thresh", kInfernoThreshold);
    styleDarkComboBox(*colorStyleComboBox);
    colorStyleComboBox->onChange = [this]()
    {
        const int id = colorStyleComboBox->getSelectedId();
        if (id >= kWhot && id <= kInfernoThreshold)
        {
            colorStyle = id;
            valuesMap["colorStyle"] = String(id);
            if (spectrogramPanel != nullptr)
            {
                spectrogramPanel->setSelectedColorMapId(id, juce::dontSendNotification);
            }
            tryToSave();
            repaint();
        }
    };
    colorStyleComboBoxLabel = new Label("Color_Style_Combo_Box_Label");
    colorStyleComboBoxLabel->setText("Color Style Combination", dontSendNotification);
    colorStyleComboBoxLabel->setColour(Label::ColourIds::textColourId, Colours::white);

    extendedColorScaleToggleButton = new ToggleButton("");
    extendedColorScaleToggleButton->addListener(this);
    extendedColorScaleToggleButton->setColour(ToggleButton::ColourIds::tickDisabledColourId, Colours::lightgrey);
    extendedColorScaleToggleButtonLabel = new Label("Extended_Scale_Toggle_Button_Label");
    extendedColorScaleToggleButtonLabel->setText("Extended Scale", dontSendNotification);
    extendedColorScaleToggleButtonLabel->setColour(Label::ColourIds::textColourId, Colours::white);

    triggerModeComboBox = new ComboBox("Trigger Mode");
    triggerModeComboBox->setEditableText(false);
    triggerModeComboBox->setJustificationType(Justification::centredLeft);
    triggerModeComboBox->addItem("Analog Threshold", 1);
    triggerModeComboBox->addItem("Digital TTL", 2);
    styleDarkComboBox(*triggerModeComboBox);
    triggerModeComboBox->onChange = [this]()
    {
        const int id = triggerModeComboBox->getSelectedId();
        if (processor != nullptr && (id == 1 || id == 2))
        {
            processor->setTriggerSourceMode(id == 2 ? 1 : 0);
            updateTriggerControlStates();
            updateTriggerSummary();
            processor->bumpStateRevision();
        }
        tryToSave();
    };
    triggerModeComboBoxLabel = new Label("Trigger_Mode_Combo_Box_Label");
    triggerModeComboBoxLabel->setText("Trigger Mode", dontSendNotification);
    triggerModeComboBoxLabel->setColour(Label::ColourIds::textColourId, Colours::white);

    ttlLineComboBox = new ComboBox("TTL Trigger Line");
    ttlLineComboBox->setEditableText(false);
    ttlLineComboBox->setJustificationType(Justification::centredLeft);
    for (int i = 1; i <= 8; ++i)
    {
        ttlLineComboBox->addItem("TTL " + String(i), i);
    }
    styleDarkComboBox(*ttlLineComboBox);
    ttlLineComboBox->onChange = [this]()
    {
        const int id = ttlLineComboBox->getSelectedId();
        if (processor != nullptr && id >= 1 && id <= 8)
        {
            processor->setTriggerTtlLine(id - 1);
            updateTriggerSummary();
            processor->bumpStateRevision();
        }
        tryToSave();
    };
    ttlLineComboBoxLabel = new Label("TTL_Line_Combo_Box_Label");
    ttlLineComboBoxLabel->setText("TTL Trigger Line", dontSendNotification);
    ttlLineComboBoxLabel->setColour(Label::ColourIds::textColourId, Colours::white);

    triggerChannelComboBox = new ComboBox("Trigger Channel");
    triggerChannelComboBox->setEditableText(false);
    triggerChannelComboBox->setJustificationType(Justification::centredLeft);
    triggerChannelComboBox->setTextWhenNothingSelected(TRANS("None"));
    triggerChannelComboBox->addSectionHeading("Trigger");
    styleDarkComboBox(*triggerChannelComboBox);
    triggerChannelComboBox->onChange = [this]()
    {
        const int id = triggerChannelComboBox->getSelectedId();
        if (processor != nullptr && id > 0)
        {
            processor->setTriggerChannelIndex(id - 1);
            updateTriggerSummary();
            processor->bumpStateRevision();
        }
        tryToSave();
    };
    triggerChannelComboBoxLabel = new Label("Trigger_Channel_Combo_Box_Label");
    triggerChannelComboBoxLabel->setText("Trigger Channel", dontSendNotification);
    triggerChannelComboBoxLabel->setColour(Label::ColourIds::textColourId, Colours::white);

    dataChannelComboBox = new ComboBox("Data Channel");
    dataChannelComboBox->setEditableText(false);
    dataChannelComboBox->setJustificationType(Justification::centredLeft);
    dataChannelComboBox->setTextWhenNothingSelected(TRANS("None"));
    dataChannelComboBox->addSectionHeading("Data");
    styleDarkComboBox(*dataChannelComboBox);
    dataChannelComboBox->onChange = [this]()
    {
        const int id = dataChannelComboBox->getSelectedId();
        if (processor != nullptr && id > 0)
        {
            processor->setDataChannelIndex(id - 1);
            processor->bumpStateRevision();
        }
        tryToSave();
    };
    dataChannelComboBoxLabel = new Label("Data_Channel_Combo_Box_Label");
    dataChannelComboBoxLabel->setText("Data Channel", dontSendNotification);
    dataChannelComboBoxLabel->setColour(Label::ColourIds::textColourId, Colours::white);

    stimuliNumberSlider = new Slider("stimuliNumberSlider");
    stimuliNumberSlider->setRange(1, 10, 1);
    stimuliNumberSlider->setSliderStyle(Slider::Rotary);
    stimuliNumberSlider->setTextBoxStyle(Slider::NoTextBox, false, 80, 20);
    stimuliNumberSlider->addListener(this);
    stimuliNumberSlider->setValue(stimuli, juce::dontSendNotification);
    stimuliNumber = new TextEditor("Number of Stimuli");
    styleDarkTextEditor(*stimuliNumber);
    stimuliNumber->setText(String(stimuli), dontSendNotification);
    stimuliNumberLabel = new Label("Stimuli_Number_Label");
    stimuliNumberLabel->setText("Stimuli Number", dontSendNotification);
    stimuliNumberLabel->setColour(Label::ColourIds::textColourId, Colours::white);

    // MULTI SPIKE AND THRESHOLD TRACKING------------------------------------------------------------------------------------------------------------------------------------------------------------------------------

    addAndMakeVisible(spikeTracker = new juce::TableListBox("Tracked Spikes", &tcon));
    tcon.setOnTableChanged([this]()
                           {
                               if (spikeTracker != nullptr)
                               {
                                   spikeTracker->updateContent();
                               }
                           });
    spikeTracker->setColour(ListBox::backgroundColourId, juce::Colour(0xff262930));
    spikeTracker->setColour(ListBox::outlineColourId, juce::Colour(0xff3d424d));
    spikeTracker->setOutlineThickness(1);
    spikeTracker->getHeader().setColour(TableHeaderComponent::backgroundColourId, juce::Colour(0xff2c303a));
    spikeTracker->getHeader().setColour(TableHeaderComponent::textColourId, juce::Colour(0xffe8ecf2));
    spikeTracker->getHeader().setColour(TableHeaderComponent::outlineColourId, juce::Colour(0xff3d424d));
    spikeTracker->getHeader().addColumn("#", 1, 32);
    spikeTracker->getHeader().addColumn("Latency", 2, 78);
    spikeTracker->getHeader().addColumn("Hit %", 3, 70);
    spikeTracker->getHeader().addColumn("Det. (uV)", 4, 72);
    spikeTracker->getHeader().addColumn("Select", 5, 48);
    spikeTracker->getHeader().addColumn("Track V", 6, 54);
    spikeTracker->getHeader().addColumn("50% Thresh", 8, 76);
    spikeTracker->getHeader().addColumn("Del", 7, 38);
    spikeTracker->updateContent();

    addAndMakeVisible(addNewSpikeButton = new juce::TextButton("+ Add Spike"));
    addNewSpikeButton->setColour(TextButton::buttonColourId, juce::Colour(0xff2f4a37));
    addNewSpikeButton->setColour(TextButton::textColourOffId, juce::Colour(0xffe8ecf2));
    addNewSpikeButton->setTooltip("Add spike group at current search window");
    addNewSpikeButton->addListener(this);

    exportCsvButton = std::make_unique<juce::TextButton>("Export CSV");
    exportCsvButton->setColour(TextButton::buttonColourId, juce::Colour(0xff2f3b4d));
    exportCsvButton->setColour(TextButton::textColourOffId, juce::Colour(0xffe8ecf2));
    exportCsvButton->setTooltip("Export tracked spike history to CSV");
    exportCsvButton->addListener(this);
    addAndMakeVisible(exportCsvButton.get());

    stimulusPanel = std::make_unique<LfpLatencyStimulusPanel>();
    stimulusPanel->onVoltageChanged = [this](float curV, float minV, float maxV)
    {
        stimulusVoltageMin = minV;
        stimulusVoltageMax = maxV;
        stimulusVoltage = curV;

        valuesMap["stimulusVoltageMin"] = String(stimulusVoltageMin, 2);
        valuesMap["stimulusVoltageMax"] = String(stimulusVoltageMax, 2);
        valuesMap["stimulusVoltage"] = String(stimulusVoltage, 2);

        if (processor != nullptr && processor->pulsePalController)
        {
            processor->pulsePalController->setMinStimulusVoltage(0.0f);
            processor->pulsePalController->setMaxStimulusVoltage(stimulusVoltageMax);
            processor->pulsePalController->setMinStimulusVoltage(stimulusVoltageMin);
            processor->pulsePalController->setStimulusVoltage(stimulusVoltage);
        }
    };
    stimulusPanel->onTrackingRatesChanged = [this](float incRate, float decRate)
    {
        trackSpike_IncreaseRate = incRate;
        trackSpike_DecreaseRate = decRate;
        valuesMap["trackSpike_IncreaseRate"] = String(trackSpike_IncreaseRate, 2);
        valuesMap["trackSpike_DecreaseRate"] = String(trackSpike_DecreaseRate, 2);
        if (processor != nullptr)
        {
            processor->setTrackingIncreaseRate(trackSpike_IncreaseRate);
            processor->setTrackingDecreaseRate(trackSpike_DecreaseRate);
        }
    };
    stimulusPanel->onInteractionFinished = [this]()
    {
        tryToSave();
    };
    stimulusPanel->onPreferredHeightChanged = [this]()
    {
        resized();
        repaint();
    };
    addAndMakeVisible(stimulusPanel.get());

    colorStyleComboBox->setSelectedId(colorStyle, juce::dontSendNotification);

    spectrogramControlPanel = new LfpLatencySpectrogramControlPanel(this);
    addAndMakeVisible(spectrogramControlPanel);

    if (!extendedColorScale && highImageThreshold > 100.0f)
    {
        const double presetMax = (highImageThreshold > 500.0f) ? 1000.0 : 500.0;
        spectrogramControlPanel->setSelectedScalePreset(presetMax, juce::dontSendNotification);
        spectrogramControlPanel->setImageThresholdMinValue(lowImageThreshold, juce::dontSendNotification);
        spectrogramControlPanel->setImageThresholdMaxValue(highImageThreshold, juce::dontSendNotification);
        spectrogramControlPanel->setImageThresholdMinValue(lowImageThreshold, juce::dontSendNotification);
        spectrogramControlPanel->setDetectionThresholdValue(detectionThreshold, juce::dontSendNotification);
    }

    extendedColorScaleToggleButton->setToggleState(extendedColorScale, juce::dontSendNotification);

    otherControlPanel = new LfpLatencyOtherControlPanel(this);
    addAndMakeVisible(otherControlPanel);
    otherControlPanel->toBack();

    spectrogramPanel = new LfpLatencySpectrogramPanel(this);
    addAndMakeVisible(spectrogramPanel);
    spectrogramPanel->setSearchBoxValue(searchBoxLocation, juce::dontSendNotification);
    spectrogramControlPanel->setSearchBoxWidthValue(searchBoxWidth, juce::dontSendNotification);

    spectrogramPanel->setSelectedColorMapId(colorStyleComboBox->getSelectedId(), juce::dontSendNotification);

    spectrogramPanel->onColorMapChanged = [this](int id)
    {
        colorStyle = id;
        if (colorStyleComboBox != nullptr)
        {
            colorStyleComboBox->setSelectedId(id, juce::dontSendNotification);
        }
        valuesMap["colorStyle"] = String(id);
        tryToSave();
        repaint();
    };

    spectrogramPanel->onAutoContrastClicked = [this]()
    {
        if (auto *spec = spectrogramPanel->getSpectrogram())
        {
            float autoLow = 0.0f, autoHigh = 100.0f;
            if (processor && spec->computeAutoContrast(*processor, autoLow, autoHigh))
            {
                double presetMax = 100.0;
                if (autoHigh > 500.0f)
                    presetMax = 1000.0;
                else if (autoHigh > 100.0f)
                    presetMax = 500.0;
                else if (autoHigh <= 10.0f)
                    presetMax = 10.0;

                spectrogramControlPanel->setSelectedScalePreset(presetMax, juce::dontSendNotification);
                spectrogramControlPanel->setImageThresholdRange(0.0, presetMax, 0.0);
                lowImageThreshold = std::clamp(autoLow, 0.0f, static_cast<float>(presetMax));
                highImageThreshold = std::clamp(autoHigh, lowImageThreshold + 1.0f, static_cast<float>(presetMax));
                detectionThreshold = std::clamp(lowImageThreshold + 0.35f * (highImageThreshold - lowImageThreshold), lowImageThreshold, highImageThreshold);

                spectrogramControlPanel->setImageThresholdMinValue(lowImageThreshold, juce::dontSendNotification);
                spectrogramControlPanel->setImageThresholdMaxValue(highImageThreshold, juce::dontSendNotification);
                spectrogramControlPanel->setImageThresholdMinValue(lowImageThreshold, juce::dontSendNotification);
                spectrogramControlPanel->setDetectionThresholdValue(detectionThreshold, juce::dontSendNotification);
                spectrogramControlPanel->setLowImageThresholdText(String(lowImageThreshold, 1) + " uV");
                spectrogramControlPanel->setDetectionThresholdText(String(detectionThreshold, 1) + " uV");
                spectrogramControlPanel->setHighImageThresholdText(String(highImageThreshold, 1) + " uV");

                extendedColorScale = (presetMax <= 10.0);
                extendedColorScaleToggleButton->setToggleState(extendedColorScale, juce::dontSendNotification);
                processor->setSelectedSpikeThreshold(detectionThreshold);

                valuesMap["lowImageThreshold"] = String(lowImageThreshold, 1);
                valuesMap["highImageThreshold"] = String(highImageThreshold, 1);
                valuesMap["detectionThreshold"] = String(detectionThreshold, 1);
                valuesMap["extendedColorScale"] = extendedColorScale ? "1" : "0";
                tryToSave();
                repaint();
            }
        }
    };

    spectrogramPanel->onResetViewClicked = [this]()
    {
        startingSample = 0;
        subsamplesPerWindow = 60;
        spectrogramControlPanel->setStartingSampleValue(0, juce::dontSendNotification);
        spectrogramControlPanel->setSubsamplesPerWindowValue(60, juce::dontSendNotification);
        valuesMap["startingSample"] = "0";
        valuesMap["subsamplesPerWindow"] = "60";
        tryToSave();
        repaint();
    };

    spectrogramPanel->onDetectionThresholdChanged = [this](float newDet)
    {
        detectionThreshold = std::clamp(newDet, lowImageThreshold, highImageThreshold);
        if (spectrogramControlPanel != nullptr)
        {
            spectrogramControlPanel->setDetectionThresholdValue(detectionThreshold, juce::dontSendNotification);
            spectrogramControlPanel->setDetectionThresholdText(String(detectionThreshold, 1) + " uV");
        }
        if (processor != nullptr)
            processor->setSelectedSpikeThreshold(detectionThreshold);
        valuesMap["detectionThreshold"] = String(detectionThreshold, 1);
        repaint();
    };

    spectrogramPanel->onThresholdInteractionFinished = [this]()
    {
        tryToSave();
    };

    spectrogramPanel->onAuxChannelsClicked = [this]()
    {
        openAuxChannelsConfig();
    };

    if (auto *spec = spectrogramPanel->getSpectrogram())
    {
        spec->onSearchLatencyChanged = [this](int sampleLatency)
        {
            setSearchBoxSampleLocation(sampleLatency);
            if (processor)
                processor->setSelectedSpikeLocation(std::clamp(sampleLatency, 0, DATA_CACHE_SIZE_SAMPLES - 1));
            valuesMap["searchBoxLocation"] = String(searchBoxLocation);
            if (spikeTracker)
                spikeTracker->updateContent();
            repaint();
        };

        spec->onSearchWidthChanged = [this](int halfWindowSamples)
        {
            searchBoxWidth = std::clamp(halfWindowSamples, 1, 1000);
            if (processor)
                processor->setSelectedSpikeWindow(searchBoxWidth);
            spectrogramControlPanel->setSearchBoxWidthValue(searchBoxWidth, juce::dontSendNotification);
            valuesMap["searchBoxWidth"] = String(searchBoxWidth);
            repaint();
        };

        spec->onAddSpikeAtSample = [this](int sampleLatency)
        {
            setSearchBoxSampleLocation(sampleLatency);
            SpikeInfo ts = {};
            ts.threshold = detectionThreshold;
            ts.spikeSampleLatency = std::clamp(sampleLatency, 0, DATA_CACHE_SIZE_SAMPLES - 1);
            ts.windowSize = searchBoxWidth;
            if (processor)
                processor->addSpikeGroup(ts, true);
            if (spikeTracker)
                spikeTracker->updateContent();
            valuesMap["searchBoxLocation"] = String(searchBoxLocation);
            tryToSave();
        };

        spec->onSelectSpikeGroup = [this](int groupIndex)
        {
            if (processor)
                processor->setSelectedSpike(groupIndex);
            if (spikeTracker)
                spikeTracker->updateContent();
            repaint();
        };

        spec->onViewportChanged = [this](int newStartSample, int newSpw)
        {
            const int maxSpw = std::max(1, static_cast<int>(spectrogramControlPanel->getSubsamplesPerWindowMaximum()));
            startingSample = std::clamp(newStartSample, 0, DATA_CACHE_SIZE_SAMPLES - 1);
            subsamplesPerWindow = std::clamp(newSpw, 1, maxSpw);
            spectrogramControlPanel->setStartingSampleValue(startingSample, juce::dontSendNotification);
            spectrogramControlPanel->setSubsamplesPerWindowValue(subsamplesPerWindow, juce::dontSendNotification);
            valuesMap["startingSample"] = String(startingSample);
            valuesMap["subsamplesPerWindow"] = String(subsamplesPerWindow);
            repaint();
        };

        spec->onInteractionFinished = [this]()
        {
            tryToSave();
        };
    }

    spectrogramControlPanel->onStartingSampleChanged = [this](int newStartingSample)
    {
        startingSample = std::clamp(newStartingSample, 0, DATA_CACHE_SIZE_SAMPLES - 1);
        valuesMap["startingSample"] = String(startingSample);
        repaint();
    };

    spectrogramControlPanel->onSubsamplesPerWindowChanged = [this](int newSpw)
    {
        const int maxSpw = std::max(1, static_cast<int>(spectrogramControlPanel->getSubsamplesPerWindowMaximum()));
        subsamplesPerWindow = std::clamp(newSpw, 1, maxSpw);
        valuesMap["subsamplesPerWindow"] = String(subsamplesPerWindow);
        repaint();
    };

    spectrogramControlPanel->onSearchBoxWidthChanged = [this](int newWidth)
    {
        searchBoxWidth = std::clamp(newWidth, 1, 1000);
        if (processor != nullptr)
            processor->setSelectedSpikeWindow(searchBoxWidth);
        valuesMap["searchBoxWidth"] = String(searchBoxWidth);
        repaint();
    };

    spectrogramControlPanel->onThresholdsEdited = [this](float low, float det, float high)
    {
        lowImageThreshold = low;
        detectionThreshold = det;
        highImageThreshold = high;
        if (processor != nullptr)
            processor->setSelectedSpikeThreshold(detectionThreshold);
        valuesMap["lowImageThreshold"] = String(lowImageThreshold, 1);
        valuesMap["detectionThreshold"] = String(detectionThreshold, 1);
        valuesMap["highImageThreshold"] = String(highImageThreshold, 1);
        repaint();
    };

    spectrogramControlPanel->onScalePresetChanged = [this](double maxRangeUv)
    {
        extendedColorScale = (maxRangeUv <= 10.0);
        if (extendedColorScaleToggleButton != nullptr)
            extendedColorScaleToggleButton->setToggleState(extendedColorScale, juce::dontSendNotification);

        const float maxF = static_cast<float>(maxRangeUv);
        lowImageThreshold = std::clamp(lowImageThreshold, 0.0f, maxF);
        highImageThreshold = std::clamp(highImageThreshold, lowImageThreshold, maxF);
        if (highImageThreshold <= lowImageThreshold)
        {
            highImageThreshold = std::min(maxF, lowImageThreshold + 1.0f);
        }
        detectionThreshold = std::clamp(detectionThreshold, lowImageThreshold, highImageThreshold);

        if (processor != nullptr)
            processor->setSelectedSpikeThreshold(detectionThreshold);

        spectrogramControlPanel->setImageThresholdMinValue(lowImageThreshold, juce::dontSendNotification);
        spectrogramControlPanel->setImageThresholdMaxValue(highImageThreshold, juce::dontSendNotification);
        spectrogramControlPanel->setImageThresholdMinValue(lowImageThreshold, juce::dontSendNotification);
        spectrogramControlPanel->setDetectionThresholdValue(detectionThreshold, juce::dontSendNotification);

        valuesMap["extendedColorScale"] = extendedColorScale ? "1" : "0";
        valuesMap["lowImageThreshold"] = String(lowImageThreshold, 1);
        valuesMap["detectionThreshold"] = String(detectionThreshold, 1);
        valuesMap["highImageThreshold"] = String(highImageThreshold, 1);
        tryToSave();
        repaint();
    };

    spectrogramControlPanel->onInteractionFinished = [this]()
    {
        tryToSave();
    };

    spectrogramControlPanel->onCollapsedChanged = [this](bool)
    {
        resized();
        repaint();
    };

    rightMiddlePanel = new LfpLatencyRightMiddlePanel(this);
    rightMiddlePanel->onTriggerThresholdChanged = [this](float val)
    {
        if (processor != nullptr)
        {
            processor->setTriggerThreshold(val);
        }
        updateTriggerSummary();
        tryToSave();
    };
    rightMiddlePanel->onSampleNoiseClicked = [this]()
    {
        if (processor != nullptr)
        {
            const auto snap = processor->getTriggerCalibrationSnapshot();
            if (snap.state == TriggerCalibrationState::SamplingNoise ||
                snap.state == TriggerCalibrationState::Armed)
            {
                processor->cancelTriggerNoiseCalibration();
            }
            else
            {
                processor->startTriggerNoiseCalibration(2.0f);
            }
        }
        updateTriggerSummary();
    };
    rightMiddlePanel->onAutoCalibrateOnStartChanged = [this](bool enabled)
    {
        if (processor != nullptr)
        {
            processor->setAutoCalibrateTriggerOnStart(enabled);
        }
        updateTriggerSummary();
        tryToSave();
    };
    rightMiddlePanel->onRefractoryMsChanged = [this](float ms)
    {
        if (processor != nullptr)
        {
            processor->setTriggerRefractoryMs(ms);
        }
        updateTriggerSummary();
        tryToSave();
    };
    rightMiddlePanel->onArtifactBlankingMsChanged = [this](float ms)
    {
        if (processor != nullptr)
        {
            processor->setArtifactBlankingMs(ms);
        }
        updateTriggerSummary();
        tryToSave();
    };

    rightMiddlePanel->setROISpikeLatencyText(String(searchBoxLocation));
    rightMiddlePanel->setROISpikeMagnitudeText("NaN");

    waveformPanel = std::make_unique<LfpLatencyWaveformPanel>();
    waveformPanel->onResetUnitWaveforms = [this](int groupIdx)
    {
        if (processor != nullptr && groupIdx >= 0)
        {
            processor->resetUnitWaveformRing(groupIdx);
        }
    };
    addAndMakeVisible(waveformPanel.get());

    syncFromProcessorState();

    setSize(700, 900);
}

LfpLatencyProcessorVisualizerContentComponent::~LfpLatencyProcessorVisualizerContentComponent()
{
    if (activeCallOutBox != nullptr)
    {
        activeCallOutBox->setLookAndFeel(nullptr);
        activeCallOutBox->dismiss();
    }
    if (exportCsvButton != nullptr)
    {
        exportCsvButton->removeListener(this);
        exportCsvButton.reset();
    }

    tryToSave();

    waveformPanel.reset();

    colorStyleComboBox = nullptr;
    colorStyleComboBoxLabel = nullptr;
    extendedColorScaleToggleButton = nullptr;
    extendedColorScaleToggleButtonLabel = nullptr;

    triggerModeComboBox = nullptr;
    triggerModeComboBoxLabel = nullptr;
    ttlLineComboBox = nullptr;
    ttlLineComboBoxLabel = nullptr;
    triggerChannelComboBox = nullptr;
    triggerChannelComboBoxLabel = nullptr;
    dataChannelComboBox = nullptr;
    dataChannelComboBoxLabel = nullptr;

    spikeTracker = nullptr;
    spikeTrackerContent = nullptr;

    stimuliNumber = nullptr;
    stimuliNumberLabel = nullptr;
    stimuliNumberSlider = nullptr;

    stimulusPanel.reset();
    apTrackLookAndFeel.reset();
}

//==============================================================================
void LfpLatencyProcessorVisualizerContentComponent::paint(Graphics &g)
{
    g.fillAll(juce::Colour(0xff2b2e34));
}

void LfpLatencyProcessorVisualizerContentComponent::resized()
{
    auto area = getLocalBounds();

    auto rightPane = area.removeFromRight(300);
    otherControlPanel->setBounds(rightPane.removeFromTop(44));
    rightPane.removeFromTop(4);
    ppControllerComponent->setBounds(rightPane.removeFromTop(PPCONTROLLER_HEIGHT));
    rightPane.removeFromTop(4);

    const int stimPrefH = (stimulusPanel != nullptr) ? stimulusPanel->getPreferredHeight() : 186;
    const int remainingHeight = rightPane.getHeight();
    if (remainingHeight >= stimPrefH + 94)
    {
        if (stimulusPanel != nullptr)
        {
            stimulusPanel->setBounds(rightPane.removeFromTop(stimPrefH));
        }
        rightPane.removeFromTop(4);
        if (waveformPanel != nullptr)
        {
            waveformPanel->setVisible(true);
            waveformPanel->setBounds(rightPane);
        }
    }
    else
    {
        if (waveformPanel != nullptr)
        {
            waveformPanel->setVisible(false);
            waveformPanel->setBounds(0, 0, 0, 0);
        }
        if (stimulusPanel != nullptr)
        {
            stimulusPanel->setBounds(rightPane);
        }
    }

    auto leftPane = area;
    const int tableHeight = std::clamp(static_cast<int>(0.22 * leftPane.getHeight()), 120, 200);
    auto leftBottom = leftPane.removeFromBottom(tableHeight);

    auto bottomToolbar = leftBottom.removeFromBottom(24);
    exportCsvButton->setBounds(bottomToolbar.removeFromRight(95));
    bottomToolbar.removeFromRight(4);
    addNewSpikeButton->setBounds(bottomToolbar.removeFromRight(100));
    spikeTracker->setBounds(leftBottom);

    const int controlHeight = (spectrogramControlPanel != nullptr)
                                  ? spectrogramControlPanel->getPreferredHeight()
                                  : 108;
    spectrogramControlPanel->setBounds(leftPane.removeFromBottom(controlHeight));
    spectrogramPanel->setBounds(leftPane);
}

bool LfpLatencyProcessorVisualizerContentComponent::keyPressed(const KeyPress &k)
{
    if (k == KeyPress::F1Key || k == KeyPress::F2Key || k == KeyPress::F3Key || k == KeyPress::F4Key)
    {
        int idx = 0;
        if (k == KeyPress::F2Key)
            idx = 1;
        else if (k == KeyPress::F3Key)
            idx = 2;
        else if (k == KeyPress::F4Key)
            idx = 3;

        if (processor != nullptr)
            processor->setSelectedSpike(idx);
        if (spikeTracker != nullptr)
            spikeTracker->updateContent();
        repaint();
        return true;
    }
    if (k == KeyPress::escapeKey)
    {
        if (processor != nullptr)
            processor->setSelectedSpike(-1);
        if (spikeTracker != nullptr)
            spikeTracker->updateContent();
        repaint();
        return true;
    }

    const int maxSearchLoc = spectrogramPanel ? spectrogramPanel->getImageHeight() : SPECTROGRAM_HEIGHT;

    // Increase search box location
    if ((k == KeyPress::rightKey || k == KeyPress::numberPad6) && (searchBoxLocation < maxSearchLoc))
    {
        searchBoxLocation = std::clamp(searchBoxLocation + 5, 0, maxSearchLoc);
        if (spectrogramPanel != nullptr)
            spectrogramPanel->setSearchBoxValue(searchBoxLocation, juce::dontSendNotification);
        if (processor != nullptr)
            processor->setSelectedSpikeLocation(getSearchBoxSampleLocation());
        valuesMap["searchBoxLocation"] = String(searchBoxLocation);
        repaint();
        return true;
    }
    // Decrease search box location
    else if ((k == KeyPress::leftKey || k == KeyPress::numberPad4) && (searchBoxLocation > 0))
    {
        searchBoxLocation = std::clamp(searchBoxLocation - 5, 0, maxSearchLoc);
        if (spectrogramPanel != nullptr)
            spectrogramPanel->setSearchBoxValue(searchBoxLocation, juce::dontSendNotification);
        if (processor != nullptr)
            processor->setSelectedSpikeLocation(getSearchBoxSampleLocation());
        valuesMap["searchBoxLocation"] = String(searchBoxLocation);
        repaint();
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

int LfpLatencyProcessorVisualizerContentComponent::getSearchBoxSampleLocation() const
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

int LfpLatencyProcessorVisualizerContentComponent::getSearchBoxWidth() const
{
    return searchBoxWidth;
}

double LfpLatencyProcessorVisualizerContentComponent::getSampleRate() const
{
    return currentSampleRate;
}

void LfpLatencyProcessorVisualizerContentComponent::setSampleRate(double sr)
{
    const double validSr = (std::isfinite(sr) && sr > 0.0) ? sr : 30000.0;
    if (std::abs(validSr - currentSampleRate) > 1.0e-6)
    {
        currentSampleRate = validSr;
        if (spectrogramControlPanel != nullptr)
        {
            spectrogramControlPanel->setSampleRate(currentSampleRate);
        }
    }
}

void LfpLatencyProcessorVisualizerContentComponent::exportSpikeHistoryToCsv()
{
    if (processor == nullptr)
    {
        return;
    }

    const auto rows = processor->getAllSpikeHistoryForExport();
    FileChooser chooser("Export Tracked Spikes CSV", CoreServices::getDefaultUserSaveDirectory(), "*.csv");
    if (!chooser.browseForFileToSave(true))
    {
        return;
    }

    File targetFile = chooser.getResult();
    if (targetFile.getFileExtension().isEmpty())
    {
        targetFile = targetFile.withFileExtension(".csv");
    }

    FileOutputStream output(targetFile);
    if (!output.openedOk())
    {
        return;
    }

    output.setPosition(0);
    output.truncate();

    const double sr = (std::isfinite(currentSampleRate) && currentSampleRate > 0.0) ? currentSampleRate : 30000.0;
    std::ostringstream csv;
    csv << "spikeGroup,trackIndex,spikeSampleNumber,triggerSampleNumber,spikeTimestamp_s,triggerTimestamp_s,spikeSampleLatency_samples,spikeLatency_ms,spikePeakValue_uV,threshold_uV,stimulusVoltage_V,sampleRate_Hz,streamId\n";
    csv << std::fixed;
    for (const auto &row : rows)
    {
        const double rowSr = (std::isfinite(row.info.sampleRate) && row.info.sampleRate > 0.0) ? row.info.sampleRate : sr;
        const double latencyMs = (static_cast<double>(row.info.spikeSampleLatency) * 1000.0) / rowSr;
        const double spikeTs = std::isfinite(row.info.spikeTimestamp) ? row.info.spikeTimestamp : -1.0;
        const double trigTs = std::isfinite(row.info.triggerTimestamp) ? row.info.triggerTimestamp : -1.0;
        const float peakVal = std::isfinite(row.info.spikePeakValue) ? row.info.spikePeakValue : 0.0f;
        const float threshVal = std::isfinite(row.info.threshold) ? row.info.threshold : 0.0f;
        const float stimVal = std::isfinite(row.info.stimulusVoltage) ? row.info.stimulusVoltage : 0.0f;

        csv << (row.groupIndex + 1) << ","
            << row.info.trackIndex << ","
            << row.info.spikeSampleNumber << ","
            << row.info.triggerSampleNumber << ","
            << std::setprecision(6) << spikeTs << ","
            << std::setprecision(6) << trigTs << ","
            << row.info.spikeSampleLatency << ","
            << std::setprecision(3) << latencyMs << ","
            << std::setprecision(2) << peakVal << ","
            << std::setprecision(2) << threshVal << ","
            << std::setprecision(3) << stimVal << ","
            << std::setprecision(2) << rowSr << ","
            << static_cast<unsigned int>(row.info.streamId) << "\n";
    }

    output.writeText(csv.str(), false, false, "\n");
    output.flush();
}

void LfpLatencyProcessorVisualizerContentComponent::sliderValueChanged(Slider *sliderThatWasMoved)
{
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

void LfpLatencyProcessorVisualizerContentComponent::buttonClicked(Button *buttonThatWasClicked)
{
    if (buttonThatWasClicked == extendedColorScaleToggleButton)
    {
        extendedColorScale = buttonThatWasClicked->getToggleState();
        if (extendedColorScale)
        {
            // If using extended scale (eg when using file reader)
            spectrogramControlPanel->setSelectedScalePreset(10.0, juce::dontSendNotification);
            spectrogramControlPanel->setImageThresholdRange(0, 10, 0);
            valuesMap["extendedColorScale"] = "1";
        }
        else
        {
            // If using regular scale (eg when using FPGA real time data)
            spectrogramControlPanel->setSelectedScalePreset(100.0, juce::dontSendNotification);
            spectrogramControlPanel->setImageThresholdRange(0, 100, 0);
            valuesMap["extendedColorScale"] = "0";
        }
        lowImageThreshold = static_cast<float>(spectrogramControlPanel->getImageThresholdMinValue());
        highImageThreshold = static_cast<float>(spectrogramControlPanel->getImageThresholdMaxValue());
        detectionThreshold = std::clamp(detectionThreshold, lowImageThreshold, highImageThreshold);
        valuesMap["lowImageThreshold"] = String(lowImageThreshold, 1);
        valuesMap["highImageThreshold"] = String(highImageThreshold, 1);
        valuesMap["detectionThreshold"] = String(detectionThreshold, 1);
        repaint();
    }
    if (buttonThatWasClicked->getName() == "Options")
    {
        if (activeCallOutBox != nullptr)
        {
            activeCallOutBox->setLookAndFeel(nullptr);
            activeCallOutBox->dismiss();
        }

        std::unique_ptr<Component> view = std::make_unique<DarkCardComponent>("viewTest");
        view->setLookAndFeel(&this->getLookAndFeel());

        view->addAndMakeVisible(colorStyleComboBox);
        view->addAndMakeVisible(colorStyleComboBoxLabel);

        view->addAndMakeVisible(extendedColorScaleToggleButton);
        view->addAndMakeVisible(extendedColorScaleToggleButtonLabel);

        view->addAndMakeVisible(triggerModeComboBox);
        view->addAndMakeVisible(triggerModeComboBoxLabel);

        view->addAndMakeVisible(triggerChannelComboBox);
        view->addAndMakeVisible(triggerChannelComboBoxLabel);

        view->addAndMakeVisible(ttlLineComboBox);
        view->addAndMakeVisible(ttlLineComboBoxLabel);

        view->addAndMakeVisible(dataChannelComboBox);
        view->addAndMakeVisible(dataChannelComboBoxLabel);

        view->addAndMakeVisible(rightMiddlePanel);

        colorStyleComboBoxLabel->setBounds(12, 10, 138, 22);
        colorStyleComboBox->setBounds(156, 10, 150, 22);

        extendedColorScaleToggleButtonLabel->setBounds(12, 38, 138, 22);
        extendedColorScaleToggleButton->setBounds(156, 38, 24, 22);

        triggerModeComboBoxLabel->setBounds(12, 66, 138, 22);
        triggerModeComboBox->setBounds(156, 66, 150, 22);

        triggerChannelComboBoxLabel->setBounds(12, 94, 138, 22);
        triggerChannelComboBox->setBounds(156, 94, 150, 22);

        ttlLineComboBoxLabel->setBounds(12, 122, 138, 22);
        ttlLineComboBox->setBounds(156, 122, 150, 22);

        dataChannelComboBoxLabel->setBounds(12, 150, 138, 22);
        dataChannelComboBox->setBounds(156, 150, 150, 22);

        rightMiddlePanel->setBounds(10, 184, 300, 195);
        updateTriggerControlStates();
        updateTriggerSummary();

        view->setSize(320, 390);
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
    if (buttonThatWasClicked == exportCsvButton.get())
    {
        exportSpikeHistoryToCsv();
        return;
    }
    tryToSave();
}

void LfpLatencyProcessorVisualizerContentComponent::tryToSave()
{
    if (isSaving || processor == nullptr)
    {
        return;
    }

    isSaving = true;
    PersistentUiState state;
    state.lowImageThreshold = lowImageThreshold;
    state.highImageThreshold = highImageThreshold;
    state.detectionThreshold = detectionThreshold;
    state.extendedColorScale = extendedColorScale;
    state.colorStyle = colorStyle;
    state.searchBoxLocation = searchBoxLocation;
    state.searchBoxWidth = searchBoxWidth;
    state.subsamplesPerWindow = subsamplesPerWindow;
    state.startingSample = startingSample;
    state.stimulusVoltage = stimulusVoltage;
    state.stimulusVoltageMin = stimulusVoltageMin;
    state.stimulusVoltageMax = stimulusVoltageMax;
    state.stimuli = stimuli;

    if (processor->pulsePalController)
    {
        state.stimulusVoltage = processor->pulsePalController->getStimulusVoltage();
        state.stimulusVoltageMin = processor->pulsePalController->getMinStimulusVoltage();
        state.stimulusVoltageMax = processor->pulsePalController->getMaxStimulusVoltage();
    }

    processor->setPersistentUiState(state);
    isSaving = false;
}

void LfpLatencyProcessorVisualizerContentComponent::syncFromProcessorState()
{
    if (processor == nullptr)
    {
        return;
    }

    const double activeSr = processor->getActiveDataSampleRate();
    if (std::isfinite(activeSr) && activeSr > 0.0)
    {
        setSampleRate(activeSr);
    }

    const PersistentUiState ui = processor->getPersistentUiState();

    colorStyle = std::clamp(ui.colorStyle, static_cast<int>(kWhot), static_cast<int>(kInfernoThreshold));
    extendedColorScale = ui.extendedColorScale;

    double presetMax = 100.0;
    if (extendedColorScale)
    {
        presetMax = 10.0;
    }
    else if (ui.highImageThreshold > 500.0f)
    {
        presetMax = 1000.0;
    }
    else if (ui.highImageThreshold > 100.0f)
    {
        presetMax = 500.0;
    }

    const float maxF = static_cast<float>(presetMax);
    lowImageThreshold = std::clamp(std::isfinite(ui.lowImageThreshold) ? ui.lowImageThreshold : 5.0f, 0.0f, maxF);
    highImageThreshold = std::clamp(std::isfinite(ui.highImageThreshold) ? ui.highImageThreshold : 80.0f, lowImageThreshold, maxF);
    if (highImageThreshold <= lowImageThreshold)
    {
        highImageThreshold = std::min(maxF, lowImageThreshold + 1.0f);
    }
    detectionThreshold = std::clamp(std::isfinite(ui.detectionThreshold) ? ui.detectionThreshold : 20.0f, lowImageThreshold, highImageThreshold);

    const int maxSearchLoc = spectrogramPanel != nullptr ? spectrogramPanel->getImageHeight() : SPECTROGRAM_HEIGHT;
    searchBoxLocation = std::clamp(ui.searchBoxLocation, 0, maxSearchLoc);
    searchBoxWidth = std::clamp(ui.searchBoxWidth, 1, 1000);
    const int maxSubsample = std::max(1, static_cast<int>(std::round(DATA_CACHE_SIZE_SAMPLES / SPECTROGRAM_HEIGHT)));
    subsamplesPerWindow = std::clamp(ui.subsamplesPerWindow, 1, maxSubsample);
    startingSample = std::clamp(ui.startingSample, 0, DATA_CACHE_SIZE_SAMPLES - 1);
    stimuli = std::clamp(ui.stimuli, 1, 10);

    if (spectrogramControlPanel != nullptr)
    {
        spectrogramControlPanel->setSelectedScalePreset(presetMax, juce::dontSendNotification);
        spectrogramControlPanel->setImageThresholdMinValue(0.0, juce::dontSendNotification);
        spectrogramControlPanel->setImageThresholdMaxValue(highImageThreshold, juce::dontSendNotification);
        spectrogramControlPanel->setImageThresholdMinValue(lowImageThreshold, juce::dontSendNotification);
        spectrogramControlPanel->setDetectionThresholdValue(detectionThreshold, juce::dontSendNotification);
        spectrogramControlPanel->setLowImageThresholdText(String(lowImageThreshold, 1) + " uV");
        spectrogramControlPanel->setDetectionThresholdText(String(detectionThreshold, 1) + " uV");
        spectrogramControlPanel->setHighImageThresholdText(String(highImageThreshold, 1) + " uV");
        spectrogramControlPanel->setStartingSampleValue(startingSample, juce::dontSendNotification);
        spectrogramControlPanel->setSubsamplesPerWindowValue(subsamplesPerWindow, juce::dontSendNotification);
        spectrogramControlPanel->setSearchBoxWidthValue(searchBoxWidth, juce::dontSendNotification);
    }

    if (spectrogramPanel != nullptr)
    {
        spectrogramPanel->setSearchBoxValue(searchBoxLocation, juce::dontSendNotification);
        spectrogramPanel->setSearchBoxWidthValue(searchBoxWidth, juce::dontSendNotification);
        spectrogramPanel->setSelectedColorMapId(colorStyle, juce::dontSendNotification);
    }

    if (colorStyleComboBox != nullptr)
    {
        colorStyleComboBox->setSelectedId(colorStyle, juce::dontSendNotification);
    }
    if (extendedColorScaleToggleButton != nullptr)
    {
        extendedColorScaleToggleButton->setToggleState(extendedColorScale, juce::dontSendNotification);
    }

    if (triggerModeComboBox != nullptr)
    {
        const int trigMode = processor->getTriggerSourceMode();
        triggerModeComboBox->setSelectedId(trigMode == static_cast<int>(TriggerSourceMode::DigitalTTL) ? 2 : 1,
                                           juce::dontSendNotification);
    }
    if (ttlLineComboBox != nullptr)
    {
        const int ttlLine = std::clamp(processor->getTriggerTtlLine(), 0, 7);
        ttlLineComboBox->setSelectedId(ttlLine + 1, juce::dontSendNotification);
    }

    const int numChannels = processor->getTotalContinuousChannels();
    if (triggerChannelComboBox != nullptr)
    {
        if (numChannels > 0)
        {
            const int trigIdx = std::clamp(processor->getTriggerChannelIndex(), 0, numChannels - 1);
            triggerChannelComboBox->setSelectedId(trigIdx + 1, juce::dontSendNotification);
        }
        else
        {
            triggerChannelComboBox->setSelectedId(0, juce::dontSendNotification);
        }
    }
    if (dataChannelComboBox != nullptr)
    {
        if (numChannels > 0)
        {
            const int dataIdx = std::clamp(processor->getDataChannelIndex(), 0, numChannels - 1);
            dataChannelComboBox->setSelectedId(dataIdx + 1, juce::dontSendNotification);
        }
        else
        {
            dataChannelComboBox->setSelectedId(0, juce::dontSendNotification);
        }
    }

    if (rightMiddlePanel != nullptr)
    {
        rightMiddlePanel->setTriggerThresholdRange(0.01, static_cast<double>(processor->getSuggestedTriggerMax()));
        rightMiddlePanel->setTriggerThresholdValue(static_cast<double>(processor->getTriggerThreshold()), juce::dontSendNotification);
        rightMiddlePanel->setAutoCalibrateOnStart(processor->getAutoCalibrateTriggerOnStart(), juce::dontSendNotification);
        rightMiddlePanel->setRefractoryMsValue(processor->getTriggerRefractoryMs(), juce::dontSendNotification);
        rightMiddlePanel->setArtifactBlankingMsValue(processor->getArtifactBlankingMs(), juce::dontSendNotification);
    }

    stimulusVoltageMin = std::clamp(std::isfinite(ui.stimulusVoltageMin) ? ui.stimulusVoltageMin : 0.5f, 0.0f, 10.0f);
    stimulusVoltageMax = std::clamp(std::isfinite(ui.stimulusVoltageMax) ? ui.stimulusVoltageMax : 10.0f, stimulusVoltageMin, 10.0f);
    stimulusVoltage = std::clamp(std::isfinite(ui.stimulusVoltage) ? ui.stimulusVoltage : stimulusVoltageMin, stimulusVoltageMin, stimulusVoltageMax);

    if (processor->pulsePalController && !processor->pulsePalController->isProtocolRunning())
    {
        processor->pulsePalController->setMinStimulusVoltage(0.0f);
        processor->pulsePalController->setMaxStimulusVoltage(stimulusVoltageMax);
        processor->pulsePalController->setMinStimulusVoltage(stimulusVoltageMin);
        processor->pulsePalController->setStimulusVoltage(stimulusVoltage);
    }

    if (stimulusPanel != nullptr)
    {
        stimulusPanel->setVoltageState(stimulusVoltage, stimulusVoltageMin, stimulusVoltageMax, true);
    }

    trackSpike_IncreaseRate = std::clamp(processor->getTrackingIncreaseRate(), 0.0f, 0.1f);
    trackSpike_DecreaseRate = std::clamp(processor->getTrackingDecreaseRate(), 0.0f, 0.1f);
    if (stimulusPanel != nullptr)
    {
        stimulusPanel->setTrackingRates(trackSpike_IncreaseRate, trackSpike_DecreaseRate, true);
    }

    if (stimuliNumberSlider != nullptr)
    {
        stimuliNumberSlider->setValue(stimuli, juce::dontSendNotification);
    }
    if (stimuliNumber != nullptr)
    {
        stimuliNumber->setText(String(stimuli), juce::dontSendNotification);
    }

    updateTriggerControlStates();
    updateTriggerSummary();
    if (spectrogramPanel != nullptr && processor != nullptr)
    {
        spectrogramPanel->updateSpectrogram(*processor, *this);
    }
    if (spikeTracker != nullptr)
    {
        spikeTracker->updateContent();
    }
    repaint();
}

void LfpLatencyProcessorVisualizerContentComponent::openAuxChannelsConfig()
{
    if (processor == nullptr || spectrogramPanel == nullptr)
    {
        return;
    }

    if (activeCallOutBox != nullptr)
    {
        activeCallOutBox->setLookAndFeel(nullptr);
        activeCallOutBox->dismiss();
    }

    auto view = std::make_unique<AuxChannelsConfigComponent>(
        processor,
        [this]()
        {
            if (processor != nullptr && spectrogramPanel != nullptr)
            {
                spectrogramPanel->updateSpectrogram(*processor, *this);
            }
            repaint();
        });
    view->setLookAndFeel(&this->getLookAndFeel());

    auto &box = juce::CallOutBox::launchAsynchronously(
        std::move(view),
        spectrogramPanel->getAuxButtonBoundsInParent(),
        this);
    box.setLookAndFeel(apTrackLookAndFeel.get());
    activeCallOutBox = &box;
}

void LfpLatencyProcessorVisualizerContentComponent::updateTriggerControlStates()
{
    const bool isDigitalTtl = (processor != nullptr &&
                               processor->getTriggerSourceMode() == static_cast<int>(TriggerSourceMode::DigitalTTL));

    if (triggerChannelComboBox != nullptr)
    {
        triggerChannelComboBox->setEnabled(!isDigitalTtl);
    }
    if (triggerChannelComboBoxLabel != nullptr)
    {
        triggerChannelComboBoxLabel->setAlpha(isDigitalTtl ? 0.5f : 1.0f);
    }
    if (rightMiddlePanel != nullptr)
    {
        rightMiddlePanel->setTriggerThresholdEnabled(!isDigitalTtl);
    }
    if (ttlLineComboBox != nullptr)
    {
        ttlLineComboBox->setEnabled(isDigitalTtl);
    }
    if (ttlLineComboBoxLabel != nullptr)
    {
        ttlLineComboBoxLabel->setAlpha(isDigitalTtl ? 1.0f : 0.5f);
    }
}

void LfpLatencyProcessorVisualizerContentComponent::updateTriggerSummary()
{
    if (processor == nullptr)
    {
        return;
    }

    const bool isDigitalTtl = (processor->getTriggerSourceMode() == static_cast<int>(TriggerSourceMode::DigitalTTL));
    const TriggerCalibrationSnapshot calSnap = processor->getTriggerCalibrationSnapshot();

    if (rightMiddlePanel != nullptr)
    {
        if (!isDigitalTtl && !rightMiddlePanel->isTriggerThresholdDragging())
        {
            rightMiddlePanel->setTriggerThresholdRange(0.01, static_cast<double>(calSnap.suggestedMax));
        }
        rightMiddlePanel->setTriggerCalibrationStatus(calSnap, isDigitalTtl);
    }

    if (otherControlPanel == nullptr)
    {
        return;
    }

    const int refractoryMs = static_cast<int>(std::lround(processor->getTriggerRefractoryMs()));
    if (isDigitalTtl)
    {
        const int ttlLine = std::clamp(processor->getTriggerTtlLine(), 0, 7) + 1;
        otherControlPanel->setTriggerSummaryText("Trig: TTL " + String(ttlLine) + " (" + String(refractoryMs) + "ms)");
    }
    else if (calSnap.state == TriggerCalibrationState::SamplingNoise)
    {
        const int pct = std::clamp(static_cast<int>(std::lround(calSnap.progress * 100.0f)), 0, 100);
        otherControlPanel->setTriggerSummaryText("Trig: Sampling noise (" + String(pct) + "%)");
    }
    else
    {
        const int trigIdx = processor->getTriggerChannelIndex();
        String chanText = "Ch" + String(trigIdx + 1);
        if (triggerChannelComboBox != nullptr && triggerChannelComboBox->getSelectedId() > 0)
        {
            const String selectedText = triggerChannelComboBox->getText().trim();
            if (selectedText.isNotEmpty() && selectedText.length() <= 8)
            {
                chanText = selectedText;
            }
        }
        const float thresh = processor->getTriggerThreshold();
        if (calSnap.state == TriggerCalibrationState::Armed)
        {
            otherControlPanel->setTriggerSummaryText("Trig: " + chanText + " (Cal on start)");
        }
        else
        {
            const int decimals = (thresh >= 10.0f) ? 1 : 2;
            otherControlPanel->setTriggerSummaryText("Trig: " + chanText + " >" + String(thresh, decimals) + " (" + String(refractoryMs) + "ms)");
        }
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
