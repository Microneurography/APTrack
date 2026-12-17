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

namespace
{
void drawStatusPill(Graphics &g, juce::Rectangle<int> bounds, const String &label, bool connected)
{
    const auto r = bounds.toFloat();
    g.setColour(connected ? juce::Colour(0xff233629) : juce::Colour(0xff262930));
    g.fillRoundedRectangle(r, 3.0f);
    g.setColour(connected ? juce::Colour(0xff4caf50).withAlpha(0.65f) : juce::Colour(0xff4a4f59));
    g.drawRoundedRectangle(r.reduced(0.5f), 3.0f, 1.0f);

    const float dotDiameter = 6.0f;
    const float dotX = r.getX() + 5.0f;
    const float dotY = r.getCentreY() - dotDiameter * 0.5f;
    g.setColour(connected ? juce::Colour(0xff4caf50) : juce::Colour(0xff78808f));
    g.fillEllipse(dotX, dotY, dotDiameter, dotDiameter);

    g.setColour(connected ? juce::Colour(0xffe8ecf2) : juce::Colour(0xff9aa3b2));
    g.setFont(juce::Font(juce::FontOptions(10.5f)));
    g.drawText(label,
               bounds.withTrimmedLeft(13).withTrimmedRight(2),
               Justification::centredLeft,
               false);
}

void drawProgressRow(Graphics &g,
                     juce::Rectangle<int> rowBounds,
                     const String &rowLabel,
                     const String &timeText,
                     float progress,
                     juce::Colour fillColour)
{
    auto area = rowBounds;
    auto labelArea = area.removeFromLeft(34);
    auto timeArea = area.removeFromRight(92);
    auto barArea = area.reduced(4, 4).toFloat();

    g.setColour(juce::Colour(0xffa8b0bf));
    g.setFont(juce::Font(juce::FontOptions(11.0f)));
    g.drawText(rowLabel, labelArea, Justification::centredLeft, false);

    g.setColour(juce::Colour(0xff22252c));
    g.fillRoundedRectangle(barArea, 3.0f);
    g.setColour(juce::Colour(0xff434854));
    g.drawRoundedRectangle(barArea, 3.0f, 0.8f);

    const float clamped = std::clamp(progress, 0.0f, 1.0f);
    if (clamped > 0.001f && barArea.getWidth() > 2.0f)
    {
        auto fillRect = barArea.withWidth(std::max(3.0f, barArea.getWidth() * clamped));
        g.setColour(fillColour);
        g.fillRoundedRectangle(fillRect, 3.0f);
    }

    g.setColour(juce::Colour(0xffe8ecf2));
    g.setFont(juce::Font(juce::FontOptions(11.0f)));
    g.drawText(timeText, timeArea, Justification::centredRight, false);
}
} // namespace

/*
    Pulse Pal controller
*/
ppControllerVisualizer::ppControllerVisualizer(LfpLatencyProcessor *processor)
{
    this->processor = processor;
    this->controller = processor != nullptr ? processor->pulsePalController.get() : nullptr;
    pulsePalConnected = (controller != nullptr) ? controller->isPulsePalConnected() : false;
    uStepperConnected = (controller != nullptr) ? controller->isUStepperConnected() : false;

    // Get last opened file path
    lastFilePath = CoreServices::getDefaultUserSaveDirectory();

    getFileButton = std::make_unique<TextButton>("Load CSV");
    getFileButton->setColour(TextButton::buttonColourId, juce::Colour(0xff3c4452));
    getFileButton->setColour(TextButton::textColourOffId, juce::Colour(0xffe8ecf2));
    getFileButton->setTooltip("Load stimulus protocol CSV (Duration, Voltage, Rate, Comment)");
    getFileButton->addListener(this);
    addAndMakeVisible(getFileButton.get());

    startStopButton = std::make_unique<TextButton>("Start");
    startStopButton->setTooltip("Start or stop the loaded stimulus protocol");
    startStopButton->addListener(this);
    startStopButton->setEnabled(false);
    updateStartStopButtonStyle(false);
    addAndMakeVisible(startStopButton.get());

    fileName_text = std::make_unique<TextEditor>("fileName_text", 0);
    fileName_text->setReadOnly(true);
    fileName_text->setCaretVisible(false);
    fileName_text->setScrollbarsShown(false);
    fileName_text->setColour(TextEditor::backgroundColourId, juce::Colour(0xff262930));
    fileName_text->setColour(TextEditor::textColourId, juce::Colour(0xffe8ecf2));
    fileName_text->setColour(TextEditor::outlineColourId, juce::Colour(0xff4a4f59));
    fileName_text->setFont(juce::Font(juce::FontOptions(11.5f)));
    fileName_text->setText("No file selected", dontSendNotification);
    addAndMakeVisible(fileName_text.get());

    reconnect_button = std::make_unique<TextButton>("Connect");
    reconnect_button->setColour(TextButton::buttonColourId, juce::Colour(0xff3c4452));
    reconnect_button->setColour(TextButton::textColourOffId, juce::Colour(0xffe8ecf2));
    reconnect_button->setTooltip("Connect or reconnect PulsePal and uStepper");
    reconnect_button->addListener(this);
    updateConnectionButtonText(pulsePalConnected);
    addAndMakeVisible(reconnect_button.get());

    startTimer(TIMER_UI, 50); // 20 Hz UI refresh
}

void ppControllerVisualizer::initialize()
{
    if (controller == nullptr)
    {
        return;
    }

    const bool connected = controller->initializeConnection();
    pulsePalConnected = connected;
    uStepperConnected = controller->isUStepperConnected();
    updateConnectionButtonText(pulsePalConnected);

    if (!connected)
    {
        AlertWindow::showMessageBoxAsync(
            AlertWindow::WarningIcon,
            "PulsePal Not Found",
            "Could not detect a connected PulsePal. You can still load and dry-run protocol CSVs, or click Connect to try again.");
    }

    repaint();
}

ppControllerVisualizer::~ppControllerVisualizer()
{
    stopTimer(TIMER_UI);
}

void ppControllerVisualizer::updateStartStopButtonStyle(bool isRunning)
{
    if (startStopButton == nullptr)
    {
        return;
    }
    startStopButton->setButtonText(isRunning ? "Stop" : "Start");
    startStopButton->setColour(TextButton::buttonColourId,
                               isRunning ? juce::Colour(0xff8c2d2d) : juce::Colour(0xff2f5a3c));
    startStopButton->setColour(TextButton::textColourOffId, juce::Colour(0xffe8ecf2));
}

void ppControllerVisualizer::updateConnectionButtonText(bool connected)
{
    if (reconnect_button == nullptr)
    {
        return;
    }
    reconnect_button->setButtonText(connected ? "Reconnect" : "Connect");
    if (connected && controller != nullptr && controller->getPulsePalVersion() > 0)
    {
        reconnect_button->setTooltip("PulsePal v" + String(controller->getPulsePalVersion()) +
                                     (uStepperConnected ? " | uStepper connected" : " | uStepper not found") +
                                     " (click to reconnect)");
    }
    else
    {
        reconnect_button->setTooltip("Connect or reconnect PulsePal and uStepper");
    }
}

void ppControllerVisualizer::paint(Graphics &g)
{
    const auto bounds = getLocalBounds().toFloat();
    g.setColour(juce::Colour(0xff343840));
    g.fillRoundedRectangle(bounds, 4.0f);
    g.setColour(juce::Colour(0xff4a4f59));
    g.drawRoundedRectangle(bounds.reduced(0.5f), 4.0f, 1.0f);

    // Header title
    g.setColour(juce::Colour(0xffe8ecf2));
    g.setFont(juce::Font(juce::FontOptions(12.0f)).boldened());
    g.drawText("PulsePal & Protocol", headerBounds, Justification::centredLeft, true);

    // Hardware status pills
    drawStatusPill(g, ppPillBounds, "PP", pulsePalConnected);
    drawStatusPill(g, usPillBounds, "uS", uStepperConnected);

    // Subtle divider under file row
    const float dividerY = static_cast<float>(stepSummaryBounds.getY() - 3);
    g.setColour(juce::Colour(0xff444954));
    g.drawHorizontalLine(static_cast<int>(dividerY), 8.0f, static_cast<float>(getWidth() - 8));

    // Step summary
    g.setColour(lastRunningState ? juce::Colour(0xff8fd3ff) : juce::Colour(0xffd0d6e0));
    g.setFont(juce::Font(juce::FontOptions(11.5f)));
    g.drawText(stepSummaryText, stepSummaryBounds, Justification::centredLeft, true);

    // Step & total progress rows
    drawProgressRow(g, stepRowBounds, "Step", stepTimeText, stepProgress, juce::Colour(0xff5b9bd5));
    drawProgressRow(g, totalRowBounds, "Total", totalTimeText, totalProgress, juce::Colour(0xff4caf50));

    // Comment row
    auto commentArea = commentRowBounds;
    auto commentLabelArea = commentArea.removeFromLeft(34);
    g.setColour(juce::Colour(0xffa8b0bf));
    g.setFont(juce::Font(juce::FontOptions(11.0f)));
    g.drawText("Note", commentLabelArea, Justification::centredLeft, false);

    g.setColour(juce::Colour(0xffd0d6e0));
    g.setFont(juce::Font(juce::FontOptions(11.0f)));
    g.drawText(commentText, commentArea.withTrimmedLeft(4), Justification::centredLeft, true);
}

void ppControllerVisualizer::paintOverChildren(Graphics & /*g*/)
{
}

void ppControllerVisualizer::resized()
{
    auto area = getLocalBounds().reduced(8, 6);

    // Row 1: Header + PP/uS pills + Connect/Reconnect button
    auto topRow = area.removeFromTop(20);
    reconnect_button->setBounds(topRow.removeFromRight(68));
    topRow.removeFromRight(4);
    usPillBounds = topRow.removeFromRight(32).reduced(0, 1);
    topRow.removeFromRight(3);
    ppPillBounds = topRow.removeFromRight(32).reduced(0, 1);
    topRow.removeFromRight(4);
    headerBounds = topRow;

    area.removeFromTop(5);

    // Row 2: Load CSV + filename + Start/Stop
    auto fileRow = area.removeFromTop(22);
    getFileButton->setBounds(fileRow.removeFromLeft(62));
    fileRow.removeFromLeft(4);
    startStopButton->setBounds(fileRow.removeFromRight(52));
    fileRow.removeFromRight(4);
    fileName_text->setBounds(fileRow);

    area.removeFromTop(6);

    // Rows 3-6: Step summary, Step progress, Total progress, Note/Comment
    stepSummaryBounds = area.removeFromTop(16);
    area.removeFromTop(3);
    stepRowBounds = area.removeFromTop(16);
    area.removeFromTop(3);
    totalRowBounds = area.removeFromTop(16);
    area.removeFromTop(3);
    commentRowBounds = area.removeFromTop(16);
}

void ppControllerVisualizer::timerCallback(int timerID)
{
    if (timerID != TIMER_UI || controller == nullptr)
    {
        return;
    }

    bool anyChanged = false;

    const bool isRunning = controller->isProtocolRunning();
    if (isRunning != lastRunningState)
    {
        lastRunningState = isRunning;
        updateStartStopButtonStyle(isRunning);
        anyChanged = true;
    }

    const bool connectedNow = controller->isPulsePalConnected();
    const bool uStepperNow = controller->isUStepperConnected();
    if (connectedNow != pulsePalConnected || uStepperNow != uStepperConnected)
    {
        pulsePalConnected = connectedNow;
        uStepperConnected = uStepperNow;
        updateConnectionButtonText(pulsePalConnected);
        anyChanged = true;
    }

    String nextStepSummary = "No protocol loaded";
    String nextStepTime = "--:-- / --:--";
    String nextTotalTime = "--:-- / --:--";
    String nextComment = "-";
    float nextStepProgress = 0.0f;
    float nextTotalProgress = 0.0f;

    const int stepIdx = controller->protocolStepNumber;
    const bool hasProtocol = !controller->protocolData.empty();
    if (startStopButton != nullptr)
    {
        startStopButton->setEnabled(hasProtocol);
    }

    if (hasProtocol && stepIdx >= 0 && stepIdx < static_cast<int>(controller->protocolData.size()))
    {
        const auto &step = controller->protocolData[static_cast<size_t>(stepIdx)];
        if (isRunning)
        {
            const int64 millisecondsNow = Time::getMillisecondCounter();
            const RelativeTime protocolStepTimeLeft = RelativeTime::milliseconds(controller->protocolStepEndingTime - millisecondsNow);
            const RelativeTime protocolTimeLeft = RelativeTime::milliseconds(controller->protocolEndingTime - millisecondsNow);

            nextStepTime = formatTimeLeftToString(protocolStepTimeLeft, step.duration);
            nextTotalTime = formatTimeLeftToString(protocolTimeLeft, controller->protocolDuration);

            if (step.duration > 0.0f)
            {
                const double rem = std::clamp(protocolStepTimeLeft.inSeconds(), 0.0, static_cast<double>(step.duration));
                nextStepProgress = static_cast<float>(1.0 - (rem / static_cast<double>(step.duration)));
            }
            if (controller->protocolDuration > 0.0f)
            {
                const double remTot = std::clamp(protocolTimeLeft.inSeconds(), 0.0, static_cast<double>(controller->protocolDuration));
                nextTotalProgress = static_cast<float>(1.0 - (remTot / static_cast<double>(controller->protocolDuration)));
            }
        }
        else
        {
            const int stepTotalSec = std::max(0, static_cast<int>(std::floor(step.duration)));
            const int totalSec = std::max(0, static_cast<int>(std::floor(controller->protocolDuration)));
            nextStepTime = "--:-- / " + formatSecondsToClock(stepTotalSec);
            nextTotalTime = "--:-- / " + formatSecondsToClock(totalSec);
            nextStepProgress = 0.0f;
            nextTotalProgress = 0.0f;
        }

        const String rateStr = (step.rate <= 0.0f) ? "Pause" : (String(step.rate, 1) + " Hz");
        nextStepSummary = "Step " + String(stepIdx + 1) + "/" + String(controller->elementCount) +
                          "  |  " + rateStr + "  |  " + String(step.voltage, 2) + " V";
        nextComment = step.comment.isNotEmpty() ? step.comment : "-";
    }
    else if (hasProtocol)
    {
        const int totalSec = std::max(0, static_cast<int>(std::floor(controller->protocolDuration)));
        nextStepSummary = "Ready (" + String(controller->elementCount) + " steps)";
        nextStepTime = "--:-- / --:--";
        nextTotalTime = "--:-- / " + formatSecondsToClock(totalSec);
        nextComment = "-";
    }

    if (nextStepSummary != stepSummaryText)
    {
        stepSummaryText = nextStepSummary;
        anyChanged = true;
    }
    if (nextStepTime != stepTimeText)
    {
        stepTimeText = nextStepTime;
        anyChanged = true;
    }
    if (nextTotalTime != totalTimeText)
    {
        totalTimeText = nextTotalTime;
        anyChanged = true;
    }
    if (nextComment != commentText)
    {
        commentText = nextComment;
        anyChanged = true;
    }
    if (std::abs(nextStepProgress - stepProgress) > 0.005f)
    {
        stepProgress = nextStepProgress;
        anyChanged = true;
    }
    if (std::abs(nextTotalProgress - totalProgress) > 0.005f)
    {
        totalProgress = nextTotalProgress;
        anyChanged = true;
    }

    if (anyChanged)
    {
        repaint();
    }
}

void ppControllerVisualizer::buttonClicked(Button *buttonThatWasClicked)
{
    if (controller == nullptr)
    {
        return;
    }

    if (buttonThatWasClicked == getFileButton.get())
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
                fileName_text->setTooltip(res.getFullPathName());
                std::cout << "Stim file path: " << res.getFullPathName() << std::endl;
                startStopButton->setEnabled(true);
            }
            else
            {
                fileName_text->setText("Invalid protocol file", dontSendNotification);
                fileName_text->setTooltip({});
                startStopButton->setEnabled(false);
                AlertWindow::showMessageBoxAsync(AlertWindow::WarningIcon,
                                                 "Invalid Protocol CSV",
                                                 "Could not parse stimulus protocol file:\n" + res.getFileName() +
                                                     "\nExpected header plus rows of: Duration (>0), Voltage, Rate (>=0), Comment.");
            }
            repaint();
        }
        else
        {
            startStopButton->setEnabled(!controller->protocolData.empty());
        }
    }
    else if (buttonThatWasClicked == startStopButton.get())
    {
        if (controller->isProtocolRunning())
        {
            controller->StopCurrentProtocol();
        }
        else
        {
            controller->StartCurrentProtocol();
        }
    }
    else if (buttonThatWasClicked == reconnect_button.get())
    {
        initialize();
    }
}

String ppControllerVisualizer::formatSecondsToClock(int totalSeconds)
{
    const int safeSec = std::max(0, totalSeconds);
    const int hours = safeSec / 3600;
    const int minutes = (safeSec / 60) % 60;
    const int seconds = safeSec % 60;

    if (hours > 0)
    {
        return String(hours) + ":" + String(minutes).paddedLeft('0', 2) + ":" + String(seconds).paddedLeft('0', 2);
    }
    return String(minutes).paddedLeft('0', 2) + ":" + String(seconds).paddedLeft('0', 2);
}

String ppControllerVisualizer::formatTimeLeftToString(RelativeTime step_secondsRemaining, float step_duration)
{
    const double remSec = std::max(0.0, step_secondsRemaining.inSeconds());
    const double durSec = std::max(0.0, static_cast<double>(step_duration));
    const int remTotal = static_cast<int>(std::floor(remSec));
    const int durTotal = static_cast<int>(std::floor(durSec));

    return formatSecondsToClock(remTotal) + " / " + formatSecondsToClock(durTotal);
}