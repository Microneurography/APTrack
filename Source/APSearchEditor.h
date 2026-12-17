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

#ifndef APSEARCHEDITOR_H_INCLUDED
#define APSEARCHEDITOR_H_INCLUDED

#include <VisualizerEditorHeaders.h>
#include <EditorHeaders.h>
#include <cstdint>
#include <memory>
#include "APSearchProcessor.h"
#include "APSearchVisualizer.h"

/**
    Compact signal-chain editor strip for the APTrack Search sink.
*/
class APSearchEditor : public VisualizerEditor
{
public:
    explicit APSearchEditor(GenericProcessor *parentNode);
    ~APSearchEditor() override;

    void resized() override;
    void updateSettings() override;
    Visualizer *createNewCanvas() override;

private:
    struct StatusPoller : juce::Timer
    {
        explicit StatusPoller(APSearchEditor &ownerRef) : owner(ownerRef) {}
        void timerCallback() override { owner.refreshFromProcessor(); }
        APSearchEditor &owner;
    };

    void syncControlsFromProcessor(bool forceRebuild);
    void refreshFromProcessor();

    APSearchProcessor *processor = nullptr;
    std::unique_ptr<juce::Label> channelLabel;
    std::unique_ptr<juce::ComboBox> channelBox;
    std::unique_ptr<juce::Label> statusLabel;
    std::unique_ptr<StatusPoller> statusPoller;

    int lastNumChannels = -1;
    uint64_t lastStateRevision = 0;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR(APSearchEditor)
};

#endif // APSEARCHEDITOR_H_INCLUDED
