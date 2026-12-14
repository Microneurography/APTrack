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

#ifndef LFPLATENCYPROCESSORVISUALIZER_H_INCLUDED
#define LFPLATENCYPROCESSORVISUALIZER_H_INCLUDED

#include <VisualizerEditorHeaders.h>
#include <cstdint>
#include "LfpLatencyProcessor.h"
#include "LfpLatencyProcessorVisualizerContentComponent.h"

/**
    Class for displaying data in any subclasses of VisualizerEditor either in the tab or separate window.

    @see Visualizer, LfpDisplayCanvas, SpikeDisplayCanvas
*/
class LfpLatencyProcessorVisualizer : public Visualizer
{
public:
    /** The class constructor, used to initialize any members. */
    LfpLatencyProcessorVisualizer(LfpLatencyProcessor *processor);

    /** The class destructor, used to deallocate memory */
    ~LfpLatencyProcessorVisualizer();

    /** Called every time when canvas is resized or moved. */
    void resized() override;

    /** Called when the component's tab becomes visible again.*/
    void refreshState() override;

    /** Called when parameters of underlying data processor are changed.*/
    void updateSettings() override;

    /** Called instead of "repaint" to avoid redrawing underlying components if not necessary.*/
    void refresh() override;

    /** Called when data acquisition is active.*/
    void beginAnimation() override;

    /** Called when data acquisition ends.*/
    void endAnimation() override;

    /** Updates spectrogram*/
    void timerCallback() override;

    /** Shuffle spectrogram to left*/
    void updateSpectrogram();

    void loadCustomParametersFromXml(XmlElement *xml) override;

private:
    // Pointer to processor
    LfpLatencyProcessor *processor = nullptr;
    uint64_t lastSeenStateRevision = 0;

    friend class LfpLatencyProcessorVisualizerContentComponent;
    friend class TableContent;

    LfpLatencyProcessorVisualizerContentComponent content;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR(LfpLatencyProcessorVisualizer);
};

#endif // LFPLATENCYPROCESSORVISUALIZER_H_INCLUDED
