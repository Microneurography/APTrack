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

#ifndef MULTICHANNELGRIDPANEL_H_INCLUDED
#define MULTICHANNELGRIDPANEL_H_INCLUDED

#include <EditorHeaders.h>
#include "APTrackColours.h"
#include "LfpLatencyProcessor.h"
#include <functional>
#include <vector>

class MultiChannelGridPanel : public Component
{
public:
    MultiChannelGridPanel();
    ~MultiChannelGridPanel() override = default;

    void paint(Graphics &g) override;
    void resized() override;
    void mouseMove(const MouseEvent &e) override;
    void mouseExit(const MouseEvent &e) override;
    void mouseDown(const MouseEvent &e) override;

    void updateSnapshot(const MultiChannelUnitSnapshot &newSnapshot,
                        int colorMapId,
                        float lowThresh,
                        float detThresh,
                        float highThresh);

    std::function<void(int globalChannelIndex)> onChannelSelectedForView;
    std::function<void(int globalChannelIndex)> onChannelAssignedAsPrimary;

private:
    struct TileHitBox
    {
        juce::Rectangle<float> bounds;
        int channelIndex = -1;
        bool fromRefinedGrid = false;
        size_t entryIndex = 0;
    };

    MultiChannelUnitSnapshot snapshot{};
    int cachedColorMapId = kInferno;
    float cachedLowThresh = 5.0f;
    float cachedDetThresh = 20.0f;
    float cachedHighThresh = 80.0f;
    bool showMeanPeak = true;

    std::unique_ptr<TextButton> peakModeButton;

    juce::Rectangle<int> allChannelsArea;
    juce::Rectangle<int> refinedArea;
    juce::Rectangle<int> footerArea;
    std::vector<TileHitBox> tileHitBoxes;

    int hoveredChannelIndex = -1;
    bool hoveredFromRefined = false;
    size_t hoveredEntryIndex = 0;

    void rebuildHitBoxes();
    float getDisplayPeak(const ChannelPeakSummary &ch) const;
    Colour computeTileColour(float peakUv, float scaleMaxUv) const;
    static Colour chooseContrastTextColour(Colour bg);

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR(MultiChannelGridPanel)
};

#endif // MULTICHANNELGRIDPANEL_H_INCLUDED
