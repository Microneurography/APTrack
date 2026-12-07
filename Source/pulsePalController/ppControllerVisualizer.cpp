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
#include "ppControllerVisualizer.h"
#include <algorithm>
#include <cmath>

/*
    Pulse Pal controller
*/
ppControllerVisualizer::ppControllerVisualizer(LfpLatencyProcessor *processor)
{
    this->processor = processor;
    this->controller = processor->pulsePalController.get();
    pulsePalConnected = true;

    // Get last opened file path
    lastFilePath = CoreServices::getDefaultUserSaveDirectory();

    // Populate GUI
    addAndMakeVisible(getFileButton = new UtilityButton("F"));
    getFileButton->setFont(FontOptions(13.0f));
    getFileButton->setButtonText("F:");
    getFileButton->addListener(this);

    addAndMakeVisible(startStopButton = new UtilityButton(">"));
    startStopButton->setFont(FontOptions(13.0f));
    startStopButton->addListener(this);
    startStopButton->setEnabled(false);

    addAndMakeVisible(fileName_text = new TextEditor("fileName_text", 0));
    fileName_text->setReadOnly(true);
    fileName_text->setText("No file selected", dontSendNotification);

    addAndMakeVisible(protocolStepSummary_text = new TextEditor("protocolStepSummary_text", 0));
    protocolStepSummary_text->setReadOnly(true);
    protocolStepSummary_text->setText("-", dontSendNotification);

    addAndMakeVisible(protocolStepSummary_label = new Label("protocolStepSummary_label"));
    protocolStepSummary_label->setText("Step summary", dontSendNotification);

    addAndMakeVisible(protocolTimeLeft_text = new TextEditor("protocolTimeLeft_text", 0));
    protocolTimeLeft_text->setReadOnly(true);
    protocolTimeLeft_text->setText("-", dontSendNotification);

    addAndMakeVisible(protocolTimeLeft_label = new Label("protocolTimeLeft_label"));
    protocolTimeLeft_label->setText("Total time left", dontSendNotification);

    addAndMakeVisible(protocolStepTimeLeft_text = new TextEditor("protocolStepTimeLeft_text", 0));
    protocolStepTimeLeft_text->setReadOnly(true);
    protocolStepTimeLeft_text->setText("-", dontSendNotification);

    addAndMakeVisible(protocolStepTimeLeft_label = new Label("protocolStepTimeLeft_label"));
    protocolStepTimeLeft_label->setText("Step time left", dontSendNotification);

    addAndMakeVisible(protocolStepComment_text = new TextEditor("protocolStepComment_text", 0));
    protocolStepComment_text->setReadOnly(true);
    protocolStepComment_text->setText("-", dontSendNotification);

    addAndMakeVisible(protocolStepComment_label = new Label("protocolStepComment_label"));
    protocolStepComment_label->setText("Comment", dontSendNotification);
    startTimer(TIMER_UI, 30); // 30fps

    addAndMakeVisible(reconnect_button = new TextButton("connect"));
    reconnect_button->addListener(this);
}

void ppControllerVisualizer::initialize()
{
    pulsePalConnected = true;

    while (!(controller->initializeConnection()))
    {
        if (!AlertWindow::showOkCancelBox(juce::AlertWindow::AlertIconType::WarningIcon, "PulsePal not connected", "A PulsePal could not be found", "Search again", "Continue without PulsePal"))
        {
            pulsePalConnected = false;
            break;
        }
    }
    if (pulsePalConnected)
    {
        getFileButton->setEnabled(true);
    }
    else
    {
        getFileButton->setEnabled(false);
    }
}

ppControllerVisualizer::~ppControllerVisualizer()
{
    stopTimer(TIMER_UI);
}

void ppControllerVisualizer::paint(Graphics &g)
{
    g.setColour(Colours::darkslategrey);
    g.drawRoundedRectangle(0, 0, 305, 130, 5, 1);
}

void ppControllerVisualizer::paintOverChildren(Graphics &g)
{
}

void ppControllerVisualizer::resized()
{
    getFileButton->setBounds(5, 5, 30, 20);
    fileName_text->setBounds(45, 5, 200, 20);
    startStopButton->setBounds(255, 5, 30, 20);

    protocolStepSummary_text->setBounds(5, 30, 150, 20);
    protocolStepSummary_label->setBounds(160, 30, 150, 20);

    protocolTimeLeft_text->setBounds(5, 55, 150, 20);
    protocolTimeLeft_label->setBounds(160, 55, 150, 20);

    protocolStepTimeLeft_text->setBounds(5, 80, 150, 20);
    protocolStepTimeLeft_label->setBounds(160, 80, 150, 20);

    protocolStepComment_text->setBounds(5, 105, 150, 20);
    protocolStepComment_label->setBounds(160, 105, 150, 20);

    reconnect_button->setBounds(255, 105, 30, 20);
}

void ppControllerVisualizer::timerCallback(int timerID)
{
    if (timerID == TIMER_UI && controller != nullptr) // UI refresh timer
    {
        const bool isRunning = controller->isProtocolRunning();
        const String desiredPlayLabel = isRunning ? "[ ]" : ">";
        if (startStopButton->getLabel() != desiredPlayLabel)
        {
            startStopButton->setLabel(desiredPlayLabel);
        }

        auto updateTextIfChanged = [](TextEditor *editor, const String &newText) -> bool
        {
            if (editor->getText() != newText)
            {
                editor->setText(newText, dontSendNotification);
                return true;
            }
            return false;
        };

        bool anyChanged = false;
        const int stepIdx = controller->protocolStepNumber;
        if (!controller->protocolData.empty() && stepIdx >= 0 && stepIdx < static_cast<int>(controller->protocolData.size()))
        {
            const auto &step = controller->protocolData[static_cast<size_t>(stepIdx)];
            if (isRunning)
            {
                const int64 millisecondsNow = Time::getMillisecondCounter();
                const RelativeTime protocolStepTimeLeft = RelativeTime::milliseconds(controller->protocolStepEndingTime - millisecondsNow);
                const RelativeTime protocolTimeLeft = RelativeTime::milliseconds(controller->protocolEndingTime - millisecondsNow);

                anyChanged |= updateTextIfChanged(protocolStepTimeLeft_text, formatTimeLeftToString(protocolStepTimeLeft, step.duration));
                anyChanged |= updateTextIfChanged(protocolTimeLeft_text, formatTimeLeftToString(protocolTimeLeft, controller->protocolDuration));
            }
            else
            {
                const int stepTotalSec = std::max(0, static_cast<int>(std::floor(step.duration)));
                const int totalSec = std::max(0, static_cast<int>(std::floor(controller->protocolDuration)));
                const String stepTotalStr = String((stepTotalSec / 60) % 60).paddedLeft('0', 2) + ":" + String(stepTotalSec % 60).paddedLeft('0', 2);
                const String totalStr = String((totalSec / 60) % 60).paddedLeft('0', 2) + ":" + String(totalSec % 60).paddedLeft('0', 2);
                anyChanged |= updateTextIfChanged(protocolStepTimeLeft_text, "--:--/" + stepTotalStr);
                anyChanged |= updateTextIfChanged(protocolTimeLeft_text, "--:--/" + totalStr);
            }

            anyChanged |= updateTextIfChanged(protocolStepSummary_text, String(stepIdx + 1) + "/" + String(controller->elementCount) + " at " + String(step.rate) + " Hz");
            anyChanged |= updateTextIfChanged(protocolStepComment_text, step.comment);
        }
        else
        {
            anyChanged |= updateTextIfChanged(protocolStepTimeLeft_text, "-");
            anyChanged |= updateTextIfChanged(protocolTimeLeft_text, "-");
            anyChanged |= updateTextIfChanged(protocolStepSummary_text, "-");
            anyChanged |= updateTextIfChanged(protocolStepComment_text, "-");
        }

        if (anyChanged)
        {
            repaint();
        }
    }
}

void ppControllerVisualizer::buttonClicked(Button *buttonThatWasClicked)
{
    if (buttonThatWasClicked == getFileButton)
    {
        String supportedExtensions = "*.csv";

        FileChooser chooseProtocolFile("Please select protocol file that you want to load",
                                       lastFilePath,
                                       supportedExtensions);

        if (chooseProtocolFile.browseForFileToOpen())
        {
            auto res = chooseProtocolFile.getResult();
            lastFilePath = res.getParentDirectory();
            if (controller->loadFile(res.getFullPathName()))
            {
                fileName_text->setText(res.getFileName(), dontSendNotification);
                std::cout << "Stim file path: " << res.getFullPathName() << std::endl;
                startStopButton->setEnabled(true);
            }
            else
            {
                fileName_text->setText("Invalid protocol file", dontSendNotification);
                startStopButton->setEnabled(false);
                AlertWindow::showMessageBoxAsync(AlertWindow::WarningIcon,
                                                 "Invalid Protocol CSV",
                                                 "Could not parse stimulus protocol file:\n" + res.getFileName() +
                                                     "\nExpected header plus rows of: Duration (>0), Voltage, Rate (>=0), Comment.");
            }
        }
        else
        {
            startStopButton->setEnabled(!controller->protocolData.empty());
        }
    }
    if (buttonThatWasClicked == startStopButton)
    {
        // start or stop the playlist
        if (controller->isProtocolRunning()) // currently running
        {
            controller->StopCurrentProtocol();
        }
        else
        { // currently stopped
            controller->StartCurrentProtocol();
        }
    }
    if (buttonThatWasClicked == reconnect_button)
    {
        initialize();
    }
}

String ppControllerVisualizer::formatTimeLeftToString(RelativeTime step_secondsRemaining, float step_duration)
{
    const double remSec = std::max(0.0, step_secondsRemaining.inSeconds());
    const double durSec = std::max(0.0, static_cast<double>(step_duration));
    const int remTotal = static_cast<int>(std::floor(remSec));
    const int durTotal = static_cast<int>(std::floor(durSec));

    return (String((remTotal / 60) % 60).paddedLeft('0', 2) +
            ":" + String(remTotal % 60).paddedLeft('0', 2) +
            "/" + String((durTotal / 60) % 60).paddedLeft('0', 2) + ":" +
            String(durTotal % 60).paddedLeft('0', 2));
}