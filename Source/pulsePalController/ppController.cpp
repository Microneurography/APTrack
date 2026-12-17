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
#include "ppController.h"
#include <algorithm>
#include <cmath>
#include <sstream>

/*
    Pulse Pal controller
*/
ppController::ppController(LfpLatencyProcessor *processor)
    : processor(processor)
{
}

ppController::~ppController()
{
    cancelPendingUpdate();
    stopTimer(TIMER_PROTOCOL);
    stopTimer(TIMER_USTEPPER);

    // Disconnect pulsePal
    if (pulsePal && pulsePalConnected)
    {
        pulsePal->abortPulseTrains(); // Make sure we stop stimulating!
        pulsePal->updateDisplay("Disconnected", "Click for menu");
        pulsePal->end();
    }
    pulsePal.reset();
    ustepper.reset();
}

bool ppController::initializeConnection()
{
    stopTimer(TIMER_PROTOCOL);
    stopTimer(TIMER_USTEPPER);
    protocolRunning = false;

    if (pulsePal && pulsePalConnected)
    {
        pulsePal->abortPulseTrains();
        pulsePal->end();
    }
    pulsePal.reset();
    pulsePalConnected = false;
    pulsePalVersion = 0;

    ustepper = std::make_unique<UStepper>();
    ustepper->initialize();
    if (ustepper->isConnected())
    {
        lastUStepperVoltage = -1.0f;
        startTimer(TIMER_USTEPPER, 500);
    }

    pulsePal = std::make_unique<PulsePal>();
    pulsePal->initialize();
    pulsePalVersion = pulsePal->getFirmwareVersion();

    if (pulsePalVersion == 0)
    {
        pulsePal.reset();
        pulsePalConnected = false;
        return false;
    }

    pulsePal->setDefaultParameters();
    pulsePal->updateDisplay("GUI Connected", "Click for Menu");
    pulsePalConnected = true;

    std::cout << "pulsePalVersion " << pulsePalVersion << std::endl;

    // abort pulse trains (if any)
    pulsePal->abortPulseTrains();

    // configure pulse pal
    pulsePal->currentOutputParams[1].isBiphasic = 0;
    pulsePal->currentOutputParams[1].restingVoltage = 0.0f;
    pulsePal->currentOutputParams[1].phase1Duration = 0.0005f;
    pulsePal->currentOutputParams[1].pulseTrainDuration = 1000.0f;
    pulsePal->currentOutputParams[1].interPulseInterval = 2.0f;
    pulsePal->currentOutputParams[1].phase1Voltage = 0.0f;
    pulsePal->currentOutputParams[1].phase2Voltage = 0.0f;

    pulsePal->currentOutputParams[2].isBiphasic = 0;
    pulsePal->currentOutputParams[2].restingVoltage = 0.0f;
    pulsePal->currentOutputParams[2].phase1Duration = 0.0005f;
    pulsePal->currentOutputParams[2].pulseTrainDuration = 1000.0f;
    pulsePal->currentOutputParams[2].interPulseInterval = 2.0f;
    pulsePal->currentOutputParams[2].phase1Voltage = 0.0f;
    pulsePal->currentOutputParams[2].phase2Voltage = 0.0f;

    pulsePal->currentOutputParams[3].isBiphasic = 0;
    pulsePal->currentOutputParams[3].restingVoltage = 0.0f;
    pulsePal->currentOutputParams[3].phase1Duration = 0.0005f + (RELAY_TTL_delay_s * 2);
    pulsePal->currentOutputParams[3].pulseTrainDuration = 1000.0f;
    pulsePal->currentOutputParams[3].interPulseInterval = 2.0f;
    pulsePal->currentOutputParams[3].phase1Voltage = 0.0f;
    pulsePal->currentOutputParams[3].phase2Voltage = 0.0f;

    pulsePal->syncAllParams();
    return true;
}

void ppController::setMinStimulusVoltage(float newMinVoltage)
{
    if (newMinVoltage < 0.0f)
    {
        newMinVoltage = 0.0f;
    }
    const float currentMax = maxStimulusVoltage.load(std::memory_order_relaxed);
    if (newMinVoltage > currentMax)
    {
        newMinVoltage = currentMax;
    }
    minStimulusVoltage.store(newMinVoltage, std::memory_order_relaxed);
    if (getStimulusVoltage() < newMinVoltage)
    {
        setStimulusVoltage(newMinVoltage);
    }
}

float ppController::getMinStimulusVoltage()
{
    return minStimulusVoltage.load(std::memory_order_relaxed);
}

void ppController::setMaxStimulusVoltage(float newMaxVoltage)
{
    if (newMaxVoltage > 10.0f)
    {
        newMaxVoltage = 10.0f;
    }
    const float currentMin = minStimulusVoltage.load(std::memory_order_relaxed);
    if (newMaxVoltage < currentMin)
    {
        newMaxVoltage = currentMin;
    }

    maxStimulusVoltage.store(newMaxVoltage, std::memory_order_relaxed);
    if (newMaxVoltage < getStimulusVoltage())
    {
        setStimulusVoltage(newMaxVoltage);
    }
}

float ppController::getMaxStimulusVoltage()
{
    return maxStimulusVoltage.load(std::memory_order_relaxed);
}

void ppController::requestStimulusVoltage(float newVoltage)
{
    const float minV = minStimulusVoltage.load(std::memory_order_relaxed);
    const float maxV = maxStimulusVoltage.load(std::memory_order_relaxed);
    const float clamped = std::clamp(newVoltage, minV, std::max(minV, maxV));
    pendingTrackingVoltage.store(clamped, std::memory_order_relaxed);
    hasPendingTrackingVoltage.store(true, std::memory_order_release);
    triggerAsyncUpdate();
}

void ppController::handleAsyncUpdate()
{
    if (hasPendingTrackingVoltage.exchange(false, std::memory_order_acq_rel))
    {
        setStimulusVoltage(pendingTrackingVoltage.load(std::memory_order_relaxed));
    }
}

void ppController::setStimulusVoltage(float newVoltage)
{
    const float minV = minStimulusVoltage.load(std::memory_order_relaxed);
    const float maxV = maxStimulusVoltage.load(std::memory_order_relaxed);
    if (newVoltage > maxV)
    {
        newVoltage = maxV;
    }
    if (newVoltage < minV)
    {
        newVoltage = minV;
    }

    stimulusVoltage.store(newVoltage, std::memory_order_relaxed);

    if (!this->pulsePalConnected || !this->pulsePal)
    {
        return;
    }

    pulsePal->currentOutputParams[1].phase1Voltage = newVoltage;
    pulsePal->currentOutputParams[2].phase1Voltage = 10.0f;
    pulsePal->currentOutputParams[3].phase1Voltage = 3.0f;

    pulsePal->syncAllParams();
    if (processor != nullptr)
    {
        processor->addMessage("setStimVoltage:" + std::to_string(newVoltage));
    }
}

float ppController::getStimulusVoltage()
{
    return stimulusVoltage.load(std::memory_order_relaxed);
}

bool ppController::isProtocolRunning()
{
    return protocolRunning;
}

void ppController::StartCurrentProtocol()
{
    if (protocolData.empty())
    {
        return;
    }

    protocolRunning = true;
    protocolStepNumber = 0;

    if (processor != nullptr)
    {
        this->processor->addMessage("starting stimulus protocol " + protocolName);
    }

    // Start Protocol Timer
    startTimer(TIMER_PROTOCOL, static_cast<int>(1000.0f * protocolData[protocolStepNumber].duration));

    // send to pulse pal
    sendProtocolStepToPulsePal(protocolData[protocolStepNumber]);

    // Calculate end times
    int64 millisecondsNow = Time::getMillisecondCounter();

    protocolEndingTime = millisecondsNow + static_cast<int64>(protocolDuration * 1000.0f);
    protocolStepEndingTime = millisecondsNow + static_cast<int64>(protocolData[protocolStepNumber].duration * 1000.0f);
}

void ppController::StopCurrentProtocol()
{
    stopTimer(TIMER_PROTOCOL); // protocol timer
    if (pulsePal && pulsePalConnected)
    {
        pulsePal->abortPulseTrains();
    }
    protocolRunning = false;
    protocolStepNumber = -1;
}

void ppController::timerCallback(int timerID)
{
    if (timerID == TIMER_USTEPPER)
    {
        if (ustepper && ustepper->isConnected())
        {
            const float sv = getStimulusVoltage();
            if (std::abs(sv - lastUStepperVoltage) > 1e-4f)
            {
                ustepper->setPosition(sv);
                lastUStepperVoltage = sv;
            }
        }
    }
    if (timerID == TIMER_PROTOCOL) // Protocol step timer
    {
        // Stop old Timer
        stopTimer(TIMER_PROTOCOL);

        // PulsePal Specific
        if (pulsePal && pulsePalConnected)
        {
            pulsePal->abortPulseTrains();
        }

        // Increment counter if there are any remaining steps in protocol
        if (protocolStepNumber + 1 < static_cast<int>(protocolData.size()))
        {
            protocolStepNumber++;

            // Start next timer
            startTimer(TIMER_PROTOCOL, static_cast<int>(1000.0f * protocolData[protocolStepNumber].duration));

            // Update protocol step end time
            int64 millisecondsNow = Time::getMillisecondCounter();

            protocolStepEndingTime = millisecondsNow + static_cast<int64>(protocolData[protocolStepNumber].duration * 1000.0f);

            // send to pulse pal
            sendProtocolStepToPulsePal(protocolData[protocolStepNumber]);
        }
        else
        {
            // If no more steps then stop timer
            StopCurrentProtocol();
        }
    }
}

bool ppController::loadFile(String file)
{
    // Stop and clear current protocol in case exists.
    StopCurrentProtocol();
    protocolData.clear();
    protocolDuration = 0.0f;
    elementCount = 0;
    protocolStepNumber = -1;
    protocolName.clear();

    File fileToRead(file);
    if (!fileToRead.existsAsFile())
    {
        return false;
    }

    StringArray protocolData_raw;
    fileToRead.readLines(protocolData_raw);

    if (protocolData_raw.size() <= 1)
    {
        return false;
    }

    // Remove headers
    protocolData_raw.remove(0);

    // Remove empty strings
    protocolData_raw.removeEmptyStrings();

    for (int ii = 0; ii < protocolData_raw.size(); ii++)
    {
        StringArray tempData = StringArray::fromTokens(protocolData_raw[ii], ",", "\"");
        if (tempData.size() < 3)
        {
            protocolData.clear();
            protocolDuration = 0.0f;
            return false;
        }

        protocolDataElement tempObj;
        tempObj.duration = tempData[0].trim().getFloatValue();
        tempObj.voltage = tempData[1].trim().getFloatValue();
        tempObj.rate = tempData[2].trim().getFloatValue();
        tempObj.comment = (tempData.size() >= 4) ? tempData[3].trim() : String();

        if (!std::isfinite(tempObj.duration) || !std::isfinite(tempObj.rate) ||
            tempObj.duration <= 0.0f || tempObj.rate < 0.0f)
        {
            protocolData.clear();
            protocolDuration = 0.0f;
            return false;
        }

        protocolDuration += tempObj.duration;
        protocolData.push_back(tempObj);
    }

    if (protocolData.empty())
    {
        return false;
    }

    elementCount = static_cast<int>(protocolData.size());
    protocolStepNumber = 0;
    protocolName = fileToRead.getFileName().toStdString();
    return true;
}

void ppController::sendProtocolStepToPulsePal(protocolDataElement protocolDataStep)
{
    std::stringstream ss;
    ss << "voltage:" << protocolDataStep.voltage << "; rate:" << protocolDataStep.rate << "; duration:" << protocolDataStep.duration;
    if (processor != nullptr)
    {
        this->processor->addMessage(ss.str()); // Send message to openephys stack.
    }
    if (!pulsePalConnected || !pulsePal) // Debug mode - no pulsepal connected.
        return;
    if (protocolDataStep.rate == 0.0f)
    {
        // if rate is 0 then treat as pause and abort pulse trains
        pulsePal->abortPulseTrains();
    }
    else
    {
        // if rate is nonzero then calculate pulse period and send to pulsepal
        float pulsePeriod = (1.0f / protocolDataStep.rate);

        pulsePal->abortPulseTrains();
        // Channel 1 - to the stimulator
        pulsePal->currentOutputParams[1].pulseTrainDuration = protocolDataStep.duration; // in sec
        pulsePal->currentOutputParams[1].interPulseInterval = pulsePeriod;
        pulsePal->currentOutputParams[1].pulseTrainDelay = RELAY_TTL_delay_s; // in sec
        // Channel 2 - feedback to TTL on acquisition
        pulsePal->currentOutputParams[2].pulseTrainDuration = protocolDataStep.duration; // in sec
        pulsePal->currentOutputParams[2].interPulseInterval = pulsePeriod;               // in sec
        pulsePal->currentOutputParams[2].pulseTrainDelay = RELAY_TTL_delay_s;
        // Channel 3 - open/close relay
        pulsePal->currentOutputParams[3].pulseTrainDuration = protocolDataStep.duration; // duration of the TTL should start before the stimulus, and end after the stimulus
        pulsePal->currentOutputParams[3].interPulseInterval = pulsePeriod - RELAY_TTL_delay_s * 2;
        pulsePal->currentOutputParams[3].pulseTrainDelay = 0;

        pulsePal->syncAllParams();

        pulsePal->triggerChannels(1, 1, 1, 0);
    }
}

String ppController::formatTimeLeftToString(RelativeTime step_secondsRemaining, float step_duration)
{
    const double remSec = std::max(0.0, step_secondsRemaining.inSeconds());
    const double durSec = std::max(0.0, static_cast<double>(step_duration));
    const int remTotal = static_cast<int>(std::floor(remSec));
    const int durTotal = static_cast<int>(std::floor(durSec));

    return (String((remTotal / 60) % 60).paddedLeft('0', 2) + ":" + String(remTotal % 60).paddedLeft('0', 2) + "/" +
            String((durTotal / 60) % 60).paddedLeft('0', 2) + ":" + String(durTotal % 60).paddedLeft('0', 2));
}