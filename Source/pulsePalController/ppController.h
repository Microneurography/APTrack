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
#include <atomic>
#include <functional>
#include <memory>
#include "serial/PulsePal.h"
#include "../LfpLatencyProcessor.h"
#include "serial/UStepper.h"

#define TIMER_PROTOCOL 0
#define TIMER_USTEPPER 1

class LfpLatencyProcessor;
struct protocolDataElement
{
    float duration = 0.0f;
    float rate = 0.0f;
    float voltage = 0.0f;
    String comment;
};

class ppController : public MultiTimer, public AsyncUpdater
{
    friend class ppControllerVisualizer;

public:
    ppController(LfpLatencyProcessor *processor);

    ~ppController();

    void setStimulusVoltage(float newVoltage);
    void requestStimulusVoltage(float newVoltage);
    float getStimulusVoltage();
    void setMinStimulusVoltage(float newMinVoltage);
    float getMinStimulusVoltage();
    void setMaxStimulusVoltage(float newMaxVoltage);
    float getMaxStimulusVoltage();

    bool initializeConnection(); // returns false if connection fails
    bool isProtocolRunning();
    bool isPulsePalConnected() const { return pulsePalConnected; }
    bool isUStepperConnected() const { return ustepper != nullptr && ustepper->isConnected(); }
    uint32_t getPulsePalVersion() const { return pulsePalVersion; }

private:
    void handleAsyncUpdate() override;

    bool protocolRunning = false;
    int protocolStepNumber = -1;

    int elementCount = 0;

    std::atomic<float> stimulusVoltage{0.0f};
    std::atomic<float> minStimulusVoltage{0.0f};
    std::atomic<float> maxStimulusVoltage{10.0f};
    std::atomic<float> pendingTrackingVoltage{0.0f};
    std::atomic<bool> hasPendingTrackingVoltage{false};

    float protocolDuration = 0.0f;

    int64 protocolStepEndingTime = 0;

    int64 protocolEndingTime = 0;

    std::vector<protocolDataElement> protocolData;
    std::string protocolName = "";

    String formatTimeLeftToString(RelativeTime step_secondsRemaining, float step_duration);

    LfpLatencyProcessor *processor = nullptr;

    bool loadFile(String file);

    void timerCallback(int timerID) override;

    std::unique_ptr<PulsePal> pulsePal;
    uint32_t pulsePalVersion = 0;

    bool pulsePalConnected = false;
    float lastUStepperVoltage = -1.0f;

    float RELAY_TTL_delay_s = 0.0005f; // The delay in seconds between
    void StopCurrentProtocol();
    void StartCurrentProtocol();

    void sendProtocolStepToPulsePal(protocolDataElement protocol);

    std::unique_ptr<UStepper> ustepper;
};