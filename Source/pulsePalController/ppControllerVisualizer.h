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
#pragma once
#include <EditorHeaders.h>
#include <functional>
#include <memory>
#include "serial/PulsePal.h"
#include "../LfpLatencyProcessor.h"

#define TIMER_UI 0

class ppControllerVisualizer : public Component,
                               public Button::Listener,
                               public MultiTimer
{
public:
    ppControllerVisualizer(LfpLatencyProcessor *processor);

    ~ppControllerVisualizer();

    void buttonClicked(Button *buttonThatWasClicked) override;

    void paint(Graphics &g) override;

    void paintOverChildren(Graphics &g) override;

    void resized() override;
    void initialize();

private:
    static String formatSecondsToClock(int totalSeconds);
    static String formatTimeLeftToString(RelativeTime step_secondsRemaining, float step_duration);

    void updateStartStopButtonStyle(bool isRunning);
    void updateConnectionButtonText(bool connected);

    std::unique_ptr<TextButton> getFileButton;
    std::unique_ptr<TextButton> startStopButton;
    std::unique_ptr<TextEditor> fileName_text;
    std::unique_ptr<TextButton> reconnect_button;

    LfpLatencyProcessor *processor = nullptr;
    ppController *controller = nullptr;
    File lastFilePath;

    void timerCallback(int timerID) override;

    bool pulsePalConnected = false;
    bool uStepperConnected = false;
    bool lastRunningState = false;

    String stepSummaryText = "No protocol loaded";
    String stepTimeText = "--:-- / --:--";
    String totalTimeText = "--:-- / --:--";
    String commentText = "-";
    float stepProgress = 0.0f;
    float totalProgress = 0.0f;

    juce::Rectangle<int> headerBounds;
    juce::Rectangle<int> ppPillBounds;
    juce::Rectangle<int> usPillBounds;
    juce::Rectangle<int> stepSummaryBounds;
    juce::Rectangle<int> stepRowBounds;
    juce::Rectangle<int> totalRowBounds;
    juce::Rectangle<int> commentRowBounds;
};