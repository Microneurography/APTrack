// LfpLatencyWaveformPanel.h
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

#ifndef LFPLATENCYWAVEFORMPANEL_H
#define LFPLATENCYWAVEFORMPANEL_H

#include <EditorHeaders.h>
#include <functional>
#include <memory>
#include "LfpLatencyProcessor.h"

class LfpLatencyWaveformPanel : public Component
{
public:
    LfpLatencyWaveformPanel();
    ~LfpLatencyWaveformPanel() override = default;

    void paint(Graphics &g) override;
    void resized() override;

    void updateWaveform(const LfpLatencyProcessor &processor,
                        int selectedGroupIndex,
                        int centerSample,
                        int halfWindow,
                        float detectionThresholdUv,
                        juce::Colour activeColour);

    std::function<void(int groupIndex)> onResetUnitWaveforms;

private:
    WaveformSnapshot snapshot;
    bool hasData = false;
    int activeGroupIndex = -1;
    float detectionThreshold = 20.0f;
    int displayCenterSample = 0;
    int displayHalfWindow = 0;
    juce::Colour waveformColour{0xff4fc3f7};

    std::unique_ptr<juce::TextButton> resetAvgButton;
    juce::Rectangle<int> plotBounds;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR(LfpLatencyWaveformPanel)
};

#endif // LFPLATENCYWAVEFORMPANEL_H
