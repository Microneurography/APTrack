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

#ifndef LFPLATENCYPROCESSOREDITOR_H_INCLUDED
#define LFPLATENCYPROCESSOREDITOR_H_INCLUDED

#include <VisualizerEditorHeaders.h>
#include <EditorHeaders.h>
#include <cstdint>
#include <memory>
#include "LfpLatencyProcessor.h"
#include "LfpLatencyProcessorVisualizer.h"

/**
    Compact editor strip for APTrack inside the Open Ephys signal chain.

    Provides quick data/trigger channel (or TTL line) selection, PulsePal
    connection status indicator, and sweep/unit latency readout.

    @see VisualizerEditor, GenericEditor
*/
class LfpLatencyProcessorEditor : public VisualizerEditor
{
public:
    /** The class constructor, used to initialize any members. */
    LfpLatencyProcessorEditor(GenericProcessor *parentNode, bool useDefaultParameterEditors);

    /** The class destructor, used to deallocate memory */
    ~LfpLatencyProcessorEditor() override;

    /** Paints the PulsePal connection LED and label. */
    void paint(Graphics &g) override;

    /** This method executes each time editor is resized. */
    void resized() override;

    /** Called whenever there is a change in the signal chain or it refreshes. */
    void updateSettings() override;

    /** Creates new canvas for visualizer editor. */
    Visualizer *createNewCanvas() override;

private:
    struct StatusPoller : juce::Timer
    {
        explicit StatusPoller(LfpLatencyProcessorEditor &ownerRef) : owner(ownerRef) {}
        void timerCallback() override { owner.refreshFromProcessor(); }
        LfpLatencyProcessorEditor &owner;
    };

    void syncControlsFromProcessor(bool forceRebuild);
    void refreshFromProcessor();

    LfpLatencyProcessor *processor = nullptr;

    std::unique_ptr<juce::Label> dataChannelLabel;
    std::unique_ptr<juce::ComboBox> dataChannelBox;
    std::unique_ptr<juce::Label> triggerChannelLabel;
    std::unique_ptr<juce::ComboBox> triggerChannelBox;
    std::unique_ptr<juce::Label> statusLabel;
    std::unique_ptr<StatusPoller> statusPoller;

    int lastTriggerMode = -1;
    int lastNumChannels = -1;
    uint64_t lastStateRevision = 0;
    bool pulsePalConnected = false;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR(LfpLatencyProcessorEditor);
};

#endif // LFPLATENCYPROCESSOREDITOR_H_INCLUDED
