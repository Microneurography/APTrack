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

#include <algorithm>
#include <array>
#include <cmath>
#include <iomanip>
#include <iostream>
#include <map>
#include <mutex>
#include <sstream>
#include <stdio.h>
#include <string>
#include <vector>

#include "LfpLatencyProcessor.h"
#include "LfpLatencyProcessorEditor.h"
#include "LfpLatencySpectrogramControlPanel.h"

std::mutex savingAndLoadingLock;

LfpLatencyProcessor::LfpLatencyProcessor()
    : GenericProcessor("APTrack"),
      fifoIndex(0),
      currentTrack(0),
      currentSample(0),
      spikeGroups(),
      dataCache(static_cast<size_t>(DATA_CACHE_SIZE_TRACKS) * DATA_CACHE_SIZE_SAMPLES, 0.0f),
      currentSweepSigned(DATA_CACHE_SIZE_SAMPLES, 0.0f),
      dataCacheTimestamps(DATA_CACHE_SIZE_TRACKS, 0),
      dataCacheTriggerTimestampsSec(DATA_CACHE_SIZE_TRACKS, -1.0),
      dataCacheSampleRates(DATA_CACHE_SIZE_TRACKS, 30000.0),
      dataCacheStreamIds(DATA_CACHE_SIZE_TRACKS, 0),
      sweepActive(false),
      eventReceived(false),
      refractorySamplesRemaining(0),
      samplesPerSubsampleWindow(60),
      samplesAfterStimulusStart(0),
      messages()
{
    pulsePalController = std::make_unique<ppController>(this);
    spikeGroups.reserve(100);
}

LfpLatencyProcessor::~LfpLatencyProcessor()
{
}

void LfpLatencyProcessor::resetDataChannel()
{
    dataChannel_idx.store(0, std::memory_order_relaxed);
}

void LfpLatencyProcessor::resetTriggerChannel()
{
    triggerChannel_idx.store(0, std::memory_order_relaxed);
}

/**
  If the processor uses a custom editor, this method must be present.
*/
AudioProcessorEditor *LfpLatencyProcessor::createEditor()
{
    editor = std::make_unique<LfpLatencyProcessorEditor>(this, true);

    return editor.get();
}

void LfpLatencyProcessor::addMessage(std::string message)
{
    const std::lock_guard<std::mutex> lock(messageQueue_mutex);
    messages.push(message);
}

void LfpLatencyProcessor::addSpike(std::string spike)
{
    const std::lock_guard<std::mutex> lock(messageQueue_mutex);
    spikes.push(spike);
}

// TODO: remove these. stimulusVoltage is handled by ppController
float LfpLatencyProcessor::getStimulusVoltage()
{
    return stimulusVoltage;
}

void LfpLatencyProcessor::setStimulusVoltage(float sv)
{
    stimulusVoltage = sv;
}

void LfpLatencyProcessor::updateSettings()
{
    createEventChannels();
}

double LfpLatencyProcessor::getActiveDataSampleRate() const
{
    return activeDataSampleRate.load(std::memory_order_relaxed);
}

bool LfpLatencyProcessor::startAcquisition()
{
    sweepActive = false;
    fifoIndex = 0;
    currentSample = 0;
    publishedCurrentSample.store(0, std::memory_order_release);
    refractorySamplesRemaining = 0;
    eventReceived.store(false, std::memory_order_release);
    std::fill(currentSweepSigned.begin(), currentSweepSigned.end(), 0.0f);
    return true;
}

bool LfpLatencyProcessor::stopAcquisition()
{
    sweepActive = false;
    fifoIndex = 0;
    currentSample = 0;
    publishedCurrentSample.store(0, std::memory_order_release);
    refractorySamplesRemaining = 0;
    eventReceived.store(false, std::memory_order_release);
    std::fill(currentSweepSigned.begin(), currentSweepSigned.end(), 0.0f);
    return true;
}

// create spike channels per stream
void LfpLatencyProcessor::createEventChannels()
{
    streamSpikeChannels.clear();

    for (const DataStream *constStream : getDataStreams())
    {
        if (constStream == nullptr)
        {
            continue;
        }

        DataStream *stream = getDataStream(constStream->getStreamId());
        if (stream == nullptr)
        {
            continue;
        }

        const auto &streamChans = stream->getContinuousChannels();
        if (streamChans.isEmpty())
        {
            continue;
        }

        int chosenLocalIdx = 0;
        for (int chIdx = 0; chIdx < streamChans.size(); ++chIdx)
        {
            if (streamChans[chIdx] != nullptr && streamChans[chIdx]->getChannelType() == ContinuousChannel::ELECTRODE)
            {
                chosenLocalIdx = chIdx;
                break;
            }
        }

        SpikeChannel *existing = nullptr;
        for (SpikeChannel *sc : stream->getSpikeChannels())
        {
            if (sc != nullptr && sc->isLocal() && sc->getIdentifier() == "aptrack.spikes")
            {
                existing = sc;
                break;
            }
        }

        if (existing != nullptr)
        {
            if (!existing->isValid())
            {
                existing->localChannelIndexes.clear();
                existing->localChannelIndexes.add(chosenLocalIdx);
                existing->setDataStream(stream, false);
            }
            if (existing->isValid())
            {
                streamSpikeChannels[stream->getStreamId()] = existing;
            }
        }
        else
        {
            SpikeChannel::Settings settings{
                SpikeChannel::SINGLE,
                "APTrack Units",
                "Action potential units tracked by APTrack",
                "aptrack.spikes",
                {chosenLocalIdx},
                8,
                32,
                true};
            auto *sc = new SpikeChannel(settings);
            sc->addProcessor(this);
            sc->setDataStream(stream, true);
            if (sc->isValid())
            {
                spikeChannels.add(sc);
                streamSpikeChannels[stream->getStreamId()] = sc;
            }
            else
            {
                delete sc;
            }
        }
    }

    for (int idx = spikeChannels.size() - 1; idx >= 0; --idx)
    {
        SpikeChannel *sc = spikeChannels[idx];
        if (sc != nullptr && sc->isLocal() && sc->getIdentifier() == "aptrack.spikes")
        {
            bool found = false;
            for (const auto &kv : streamSpikeChannels)
            {
                if (kv.second == sc)
                {
                    found = true;
                    break;
                }
            }
            if (!found)
            {
                spikeChannels.remove(idx);
            }
        }
    }
}

void LfpLatencyProcessor::setParameter(int parameterIndex, float newValue)
{
}

void LfpLatencyProcessor::addSpikeGroup(SpikeInfo templateSpike, bool isSelected)
{
    const std::lock_guard<std::mutex> lock(spikeGroups_mutex);
    SpikeGroup s;
    s.templateSpike = templateSpike;
    s.templateSpike.windowSize = std::max(1, s.templateSpike.windowSize);
    s.templateSpike.spikeSampleLatency = std::clamp(s.templateSpike.spikeSampleLatency, 0, DATA_CACHE_SIZE_SAMPLES - 1);
    s.spikeHistory.reserve(100);
    if (isSelected)
    {
        for (auto &group : spikeGroups)
        {
            group.isActive = false;
        }
        s.isActive = true;
    }
    spikeGroups.push_back(std::move(s));
}

void LfpLatencyProcessor::removeSpikeGroup(int i)
{
    const std::lock_guard<std::mutex> lock(spikeGroups_mutex);
    if (i < 0 || static_cast<size_t>(i) >= spikeGroups.size())
    {
        return;
    }
    spikeGroups.erase(spikeGroups.begin() + i);
}

bool LfpLatencyProcessor::getSpikeGroupSnapshot(int i, SpikeGroupSnapshot &out)
{
    const std::lock_guard<std::mutex> lock(spikeGroups_mutex);
    if (i < 0 || static_cast<size_t>(i) >= spikeGroups.size())
    {
        return false;
    }
    const auto &sg = spikeGroups[static_cast<size_t>(i)];
    out.templateSpike = sg.templateSpike;
    out.isTracking = sg.isTracking;
    out.isActive = sg.isActive;
    out.stimulusVoltage50pct = sg.stimulusVoltage50pct;
    out.recentHits = 0;
    for (const auto &trial : sg.recentHistory)
    {
        if (trial.detected)
        {
            ++out.recentHits;
        }
    }
    out.recentTrials = static_cast<int>(sg.recentHistory.size());
    return true;
}

int LfpLatencyProcessor::getSpikeGroupCount()
{
    const std::lock_guard<std::mutex> lock(spikeGroups_mutex);
    return static_cast<int>(spikeGroups.size());
}

uint32_t LfpLatencyProcessor::getCurrentTrack() const
{
    return currentTrack.load(std::memory_order_acquire);
}

int LfpLatencyProcessor::getPublishedCurrentSample() const
{
    return publishedCurrentSample.load(std::memory_order_acquire);
}

std::vector<SpikeGroupOverlay> LfpLatencyProcessor::getSpikeGroupOverlays(int maxTrackAge)
{
    const std::lock_guard<std::mutex> lock(spikeGroups_mutex);
    const uint32_t ct = currentTrack.load(std::memory_order_acquire);

    std::vector<SpikeGroupOverlay> overlays;
    overlays.reserve(spikeGroups.size());

    for (size_t idx = 0; idx < spikeGroups.size(); ++idx)
    {
        const auto &sg = spikeGroups[idx];
        SpikeGroupOverlay overlay;
        overlay.groupIndex = static_cast<int>(idx);
        overlay.templateSpike = sg.templateSpike;
        overlay.isActive = sg.isActive;
        overlay.isTracking = sg.isTracking;
        overlay.hasLastTrial = !sg.recentHistory.empty();
        overlay.lastTrialHit = sg.recentHistory.empty() ? false : sg.recentHistory.back().detected;

        if (ct > 0 && maxTrackAge > 0)
        {
            for (auto it = sg.spikeHistory.rbegin(); it != sg.spikeHistory.rend(); ++it)
            {
                if (it->trackIndex < 0)
                {
                    break;
                }
                const uint32_t ti = static_cast<uint32_t>(it->trackIndex);
                if (ti > ct)
                {
                    continue;
                }
                const uint32_t age = ct - ti;
                if (age >= static_cast<uint32_t>(maxTrackAge))
                {
                    break;
                }
                overlay.recentPoints.push_back({static_cast<int>(age), it->spikeSampleLatency});
            }
        }

        overlays.push_back(std::move(overlay));
    }

    return overlays;
}

float LfpLatencyProcessor::getPeakInWindow(int trackAge, int centerSample, int halfWindow)
{
    if (currentTrack.load(std::memory_order_acquire) == 0)
    {
        return -1.0f;
    }

    const float *row = getdataCacheRow(trackAge);
    if (row == nullptr)
    {
        return -1.0f;
    }

    const int hw = std::max(1, halfWindow);
    const int winStart = std::clamp(centerSample - hw, 0, DATA_CACHE_SIZE_SAMPLES - 1);
    const int winEnd = std::clamp(centerSample + hw, winStart + 1, DATA_CACHE_SIZE_SAMPLES);
    return *std::max_element(row + winStart, row + winEnd);
}

std::vector<SpikeExportRow> LfpLatencyProcessor::getAllSpikeHistoryForExport()
{
    const std::lock_guard<std::mutex> lock(spikeGroups_mutex);
    std::vector<SpikeExportRow> rows;
    size_t total = 0;
    for (const auto &sg : spikeGroups)
    {
        total += sg.spikeHistory.size();
    }
    rows.reserve(total);

    for (size_t idx = 0; idx < spikeGroups.size(); ++idx)
    {
        for (const auto &sp : spikeGroups[idx].spikeHistory)
        {
            rows.push_back({static_cast<int>(idx), sp});
        }
    }
    return rows;
}

int LfpLatencyProcessor::getSelectedSpike()
{
    const std::lock_guard<std::mutex> lock(spikeGroups_mutex);
    for (size_t i = 0; i < spikeGroups.size(); i++)
    {
        if (spikeGroups[i].isActive)
        {
            return static_cast<int>(i);
        }
    }

    return -1;
}

int LfpLatencyProcessor::getTrackingSpike()
{
    const std::lock_guard<std::mutex> lock(spikeGroups_mutex);
    for (size_t i = 0; i < spikeGroups.size(); i++)
    {
        if (spikeGroups[i].isTracking)
        {
            return static_cast<int>(i);
        }
    }

    return -1;
}

void LfpLatencyProcessor::setSelectedSpike(int i)
{
    const std::lock_guard<std::mutex> lock(spikeGroups_mutex);
    // Set the current selected spike. Only one allowed.
    for (size_t x = 0; x < spikeGroups.size(); x++)
    {
        spikeGroups[x].isActive = (static_cast<int>(x) == i);
    }
}

void LfpLatencyProcessor::setSelectedSpikeLocation(int loc)
{
    const std::lock_guard<std::mutex> lock(spikeGroups_mutex);
    for (auto &sg : spikeGroups)
    {
        if (sg.isActive)
        {
            sg.templateSpike.spikeSampleLatency = std::clamp(loc, 0, DATA_CACHE_SIZE_SAMPLES - 1);
            return;
        }
    }
}

void LfpLatencyProcessor::setSelectedSpikeThreshold(float val)
{
    const std::lock_guard<std::mutex> lock(spikeGroups_mutex);
    for (auto &sg : spikeGroups)
    {
        if (sg.isActive)
        {
            sg.templateSpike.threshold = val;
            return;
        }
    }
}

void LfpLatencyProcessor::setSelectedSpikeWindow(int window)
{
    const std::lock_guard<std::mutex> lock(spikeGroups_mutex);
    for (auto &sg : spikeGroups)
    {
        if (sg.isActive)
        {
            sg.templateSpike.windowSize = std::max(1, window);
            return;
        }
    }
}

void LfpLatencyProcessor::setTrackingSpike(int i)
{
    const std::lock_guard<std::mutex> lock(spikeGroups_mutex);
    // Set the current tracking spike. Only one allowed.
    for (size_t x = 0; x < spikeGroups.size(); x++)
    {
        spikeGroups[x].isTracking = (static_cast<int>(x) == i);
    }
}

void LfpLatencyProcessor::trackThreshold()
{
    // if the threshold is being tracked
}

float LfpLatencyProcessor::getTrackingIncreaseRate()
{
    return trackingIncreaseRate.load(std::memory_order_relaxed);
}

void LfpLatencyProcessor::setTrackingIncreaseRate(float sv)
{
    trackingIncreaseRate.store(sv, std::memory_order_relaxed);
}

float LfpLatencyProcessor::getTrackingDecreaseRate()
{
    return trackingDecreaseRate.load(std::memory_order_relaxed);
}

void LfpLatencyProcessor::setTrackingDecreaseRate(float sv)
{
    trackingDecreaseRate.store(sv, std::memory_order_relaxed);
}

void LfpLatencyProcessor::emitUnitTextEvent(const std::string &jsonMsg,
                                            int64_t spikeSampleNumber,
                                            int64_t dataBlockStartSample,
                                            double dataSr)
{
    const double safeSr = (std::isfinite(dataSr) && dataSr > 0.0) ? dataSr : 30000.0;
    const int64_t deltaMs = static_cast<int64_t>(std::llround(static_cast<double>(dataBlockStartSample - spikeSampleNumber) * 1000.0 / safeSr));
    const int64 adjustedSystemTimeMs = juce::Time::currentTimeMillis() - deltaMs;
    const juce::String msg(jsonMsg);

    if (const EventChannel *msgChan = getMessageChannel();
        msgChan != nullptr && msg.getNumBytesAsUTF8() < msgChan->getDataSize())
    {
        TextEventPtr ev = TextEvent::createTextEvent(msgChan, adjustedSystemTimeMs, msg);
        if (ev != nullptr)
        {
            addEvent(ev.get(), 1);
            return;
        }
    }

    broadcastMessage(msg);
}

void LfpLatencyProcessor::trackSpikes(uint32_t ct,
                                      uint16_t dataStreamId,
                                      int64_t dataBlockStartSample,
                                      double dataBlockStartTs,
                                      double dataSr,
                                      bool forceLock)
{
    if (ct == 0 || !sweepActive)
    {
        return;
    }

    struct PendingDetection
    {
        std::string json;
        int64_t spikeSampleNumber = 0;
        double spikeTimestamp = -1.0;
        int spikeSampleLatency = 0;
        float threshold = 0.0f;
        uint16_t sortedId = 0;
        uint16_t streamId = 0;
    };

    std::vector<PendingDetection> pendingDetections;
    {
        std::unique_lock<std::mutex> lock(spikeGroups_mutex, std::defer_lock);
        if (forceLock)
        {
            lock.lock();
        }
        else if (!lock.try_lock())
        {
            return;
        }

        const uint32_t trackSlot = ct % DATA_CACHE_SIZE_TRACKS;
        const float *trackPtr = dataCache.data() + static_cast<size_t>(trackSlot) * DATA_CACHE_SIZE_SAMPLES;
        const int64_t trigSampleNum = dataCacheTimestamps[trackSlot];
        const double trigTsSec = dataCacheTriggerTimestampsSec[trackSlot];
        const double rawSweepSr = dataCacheSampleRates[trackSlot];
        const double sweepSr = (std::isfinite(rawSweepSr) && rawSweepSr > 0.0)
                                   ? rawSweepSr
                                   : ((std::isfinite(dataSr) && dataSr > 0.0) ? dataSr : 30000.0);
        const uint16_t sweepStreamId = (dataCacheStreamIds[trackSlot] != 0) ? dataCacheStreamIds[trackSlot] : dataStreamId;

        const float stimVoltage = pulsePalController ? pulsePalController->getStimulusVoltage() : 0.0f;
        const float decRate = trackingDecreaseRate.load(std::memory_order_relaxed);
        const float incRate = trackingIncreaseRate.load(std::memory_order_relaxed);

        for (size_t i = 0; i < spikeGroups.size(); i++)
        {
            auto &curSpikeGroup = spikeGroups[i];
            auto &templateSpike = curSpikeGroup.templateSpike;

            const int windowSize = std::max(1, templateSpike.windowSize);
            const int latency = std::clamp(templateSpike.spikeSampleLatency, 0, DATA_CACHE_SIZE_SAMPLES - 1);
            const int winStart = std::max(0, latency - windowSize);
            const int winEnd = std::min(DATA_CACHE_SIZE_SAMPLES, latency + windowSize);

            if (winStart >= winEnd || currentSample < winEnd || curSpikeGroup.lastEvaluatedTrack == ct)
            {
                continue;
            }
            curSpikeGroup.lastEvaluatedTrack = ct;

            bool spikeDetected = false;
            auto maxValInWindow = std::max_element(trackPtr + winStart, trackPtr + winEnd);
            if (*maxValInWindow >= templateSpike.threshold)
            {
                SpikeInfo newSpike = {};
                newSpike.spikeSampleLatency = static_cast<int>(maxValInWindow - trackPtr);
                newSpike.windowSize = windowSize;
                newSpike.threshold = templateSpike.threshold;
                newSpike.stimulusVoltage = stimVoltage;
                newSpike.spikePeakValue = *maxValInWindow;
                newSpike.triggerSampleNumber = trigSampleNum;
                newSpike.spikeSampleNumber = trigSampleNum + newSpike.spikeSampleLatency;
                newSpike.sampleRate = sweepSr;
                newSpike.streamId = sweepStreamId;
                newSpike.triggerTimestamp = trigTsSec;
                newSpike.trackIndex = static_cast<int>(ct);

                double resolvedSpikeTs = -1.0;
                if (sweepStreamId == dataStreamId && getTimestampForSample(dataStreamId, newSpike.spikeSampleNumber, resolvedSpikeTs))
                {
                    newSpike.spikeTimestamp = resolvedSpikeTs;
                }
                else if (dataBlockStartTs >= 0.0 && sweepStreamId == dataStreamId)
                {
                    newSpike.spikeTimestamp = dataBlockStartTs + static_cast<double>(newSpike.spikeSampleNumber - dataBlockStartSample) / sweepSr;
                }
                else if (trigTsSec >= 0.0)
                {
                    newSpike.spikeTimestamp = trigTsSec + static_cast<double>(newSpike.spikeSampleLatency) / sweepSr;
                }
                else
                {
                    newSpike.spikeTimestamp = static_cast<double>(newSpike.spikeSampleNumber) / sweepSr;
                }

                curSpikeGroup.spikeHistory.push_back(newSpike);
                templateSpike.spikeSampleLatency = newSpike.spikeSampleLatency;
                spikeDetected = true;

                const double jsonThresh = std::isfinite(newSpike.threshold) ? static_cast<double>(newSpike.threshold) : 0.0;
                const double jsonStimV = std::isfinite(newSpike.stimulusVoltage) ? static_cast<double>(newSpike.stimulusVoltage) : 0.0;
                const double jsonPeak = std::isfinite(newSpike.spikePeakValue) ? static_cast<double>(newSpike.spikePeakValue) : 0.0;
                const double jsonSpikeTs = std::isfinite(newSpike.spikeTimestamp) ? newSpike.spikeTimestamp : -1.0;
                const double jsonTrigTs = std::isfinite(newSpike.triggerTimestamp) ? newSpike.triggerTimestamp : -1.0;
                const double jsonSr = std::isfinite(newSpike.sampleRate) ? newSpike.sampleRate : 30000.0;

                std::stringstream json_out;
                json_out << std::setprecision(9)
                         << "{"
                         << "\"spikeSampleLatency\":" << newSpike.spikeSampleLatency
                         << ",\"windowSize\":" << newSpike.windowSize
                         << ",\"threshold\":" << jsonThresh
                         << ",\"stimulusVoltage\":" << jsonStimV
                         << ",\"spikePeakValue\":" << jsonPeak
                         << ",\"spikeSampleNumber\":" << newSpike.spikeSampleNumber
                         << ",\"triggerSampleNumber\":" << newSpike.triggerSampleNumber
                         << ",\"spikeTimestamp\":" << jsonSpikeTs
                         << ",\"triggerTimestamp\":" << jsonTrigTs
                         << ",\"sampleRate\":" << jsonSr
                         << ",\"streamId\":" << newSpike.streamId
                         << ",\"trackIndex\":" << newSpike.trackIndex
                         << ",\"spikeGroup\":" << i
                         << "}";

                PendingDetection det;
                det.json = json_out.str();
                det.spikeSampleNumber = newSpike.spikeSampleNumber;
                det.spikeTimestamp = jsonSpikeTs;
                det.spikeSampleLatency = newSpike.spikeSampleLatency;
                det.threshold = static_cast<float>(jsonThresh);
                det.sortedId = static_cast<uint16_t>(std::min<size_t>(i + 1, 65535));
                det.streamId = sweepStreamId;
                pendingDetections.push_back(std::move(det));
            }

            curSpikeGroup.recentHistory.push_back({spikeDetected, stimVoltage});
            while (curSpikeGroup.recentHistory.size() > SpikeGroup::kRecentHistoryWindow)
            {
                curSpikeGroup.recentHistory.pop_front();
            }

            if (curSpikeGroup.isTracking)
            {
                if (pulsePalController)
                {
                    const float targetVoltage = spikeDetected ? (stimVoltage - decRate) : (stimVoltage + incRate);
                    pulsePalController->requestStimulusVoltage(targetVoltage);
                }

                if (curSpikeGroup.recentHistory.size() == SpikeGroup::kRecentHistoryWindow)
                {
                    int hits = 0;
                    float voltageSum = 0.0f;
                    for (const auto &trial : curSpikeGroup.recentHistory)
                    {
                        if (trial.detected)
                        {
                            ++hits;
                        }
                        voltageSum += trial.stimulusVoltage;
                    }
                    if (hits == static_cast<int>(SpikeGroup::kRecentHistoryWindow / 2))
                    {
                        curSpikeGroup.stimulusVoltage50pct = voltageSum / static_cast<float>(curSpikeGroup.recentHistory.size());
                    }
                }
            }
        }
    }

    for (const auto &det : pendingDetections)
    {
        emitUnitTextEvent(det.json, det.spikeSampleNumber, dataBlockStartSample, dataSr);

        auto scIt = streamSpikeChannels.find(det.streamId);
        if (scIt != streamSpikeChannels.end())
        {
            SpikeChannel *sc = scIt->second;
            if (sc != nullptr && sc->isValid())
            {
                Spike::Buffer spikeBuf(sc);
                const int preSamples = static_cast<int>(sc->getPrePeakSamples());
                const int totalSamples = static_cast<int>(sc->getTotalSamples());

                for (int s = 0; s < totalSamples; ++s)
                {
                    const int sweepSample = det.spikeSampleLatency - preSamples + s;
                    const float val = (sweepSample >= 0 && sweepSample < DATA_CACHE_SIZE_SAMPLES)
                                          ? currentSweepSigned[static_cast<size_t>(sweepSample)]
                                          : 0.0f;
                    spikeBuf.set(0, s, val);
                }

                Array<float> thresholds;
                thresholds.add(det.threshold);

                SpikePtr spike = Spike::createSpike(sc, det.spikeSampleNumber, thresholds, spikeBuf, det.sortedId, det.spikeTimestamp);
                if (spike != nullptr)
                {
                    GenericProcessor::addSpike(spike.get());
                }
            }
        }
    }
}

void LfpLatencyProcessor::process(AudioSampleBuffer &buffer)
{
    if (getNumDataStreams() == 0)
    {
        return;
    }

    const int numChannels = buffer.getNumChannels();
    const int dataIdx = dataChannel_idx.load(std::memory_order_relaxed);
    const int trigIdx = triggerChannel_idx.load(std::memory_order_relaxed);

    if (numChannels <= 0 || dataIdx < 0 || trigIdx < 0 || dataIdx >= numChannels || trigIdx >= numChannels)
    {
        return;
    }

    const ContinuousChannel *dataChan = getContinuousChannel(dataIdx);
    const ContinuousChannel *trigChan = getContinuousChannel(trigIdx);
    if (dataChan == nullptr || trigChan == nullptr)
    {
        return;
    }

    const uint16_t dataStreamId = dataChan->getStreamId();
    const uint16_t trigStreamId = trigChan->getStreamId();
    const DataStream *dataStream = getDataStream(dataStreamId);
    const DataStream *trigStream = getDataStream(trigStreamId);
    if (dataStream == nullptr || trigStream == nullptr)
    {
        return;
    }

    const int64_t dataBlockStartSample = getFirstSampleNumberForBlock(dataStreamId);
    const int dataNSamples = std::min(static_cast<int>(getNumSamplesInBlock(dataStreamId)), buffer.getNumSamples());
    const double rawDataSr = static_cast<double>(dataStream->getSampleRate());
    const double dataSr = (std::isfinite(rawDataSr) && rawDataSr > 0.0) ? rawDataSr : 30000.0;
    const double dataBlockStartTs = getFirstTimestampForBlock(dataStreamId);

    activeDataSampleRate.store(dataSr, std::memory_order_relaxed);

    if (dataNSamples <= 0)
    {
        return;
    }

    const int refractorySamples = std::max(1, static_cast<int>(dataSr * 0.2));
    const float stimThresh = stimulus_threshold.load(std::memory_order_relaxed);

    const float *bufPtr = buffer.getReadPointer(dataIdx);
    const float *bufPtr_pulses = buffer.getReadPointer(trigIdx);

    std::array<int, 32> mappedTriggerSamples{};
    size_t numMappedTriggers = 0;
    size_t mappedCursor = 0;

    if (trigStreamId != dataStreamId)
    {
        const int trigNSamples = std::min(static_cast<int>(getNumSamplesInBlock(trigStreamId)), buffer.getNumSamples());
        const int64_t trigBlockStartSample = getFirstSampleNumberForBlock(trigStreamId);
        const double rawTrigSr = static_cast<double>(trigStream->getSampleRate());
        const double trigSr = (std::isfinite(rawTrigSr) && rawTrigSr > 0.0) ? rawTrigSr : 30000.0;
        const double trigBlockStartTs = getFirstTimestampForBlock(trigStreamId);

        for (int m = 0; m < trigNSamples; ++m)
        {
            if (std::abs(bufPtr_pulses[m]) > stimThresh)
            {
                int mappedN = 0;
                if (trigBlockStartTs >= 0.0 && dataBlockStartTs >= 0.0)
                {
                    double trigSampleTs = 0.0;
                    if (!getTimestampForSample(trigStreamId, trigBlockStartSample + m, trigSampleTs))
                    {
                        trigSampleTs = trigBlockStartTs + static_cast<double>(m) / trigSr;
                    }
                    mappedN = static_cast<int>(std::llround((trigSampleTs - dataBlockStartTs) * dataSr));
                }
                else
                {
                    mappedN = static_cast<int>((static_cast<int64_t>(m) * dataNSamples) / std::max(1, trigNSamples));
                }

                mappedN = std::clamp(mappedN, 0, dataNSamples - 1);
                if (numMappedTriggers < mappedTriggerSamples.size() &&
                    (numMappedTriggers == 0 || mappedN > mappedTriggerSamples[numMappedTriggers - 1]))
                {
                    mappedTriggerSamples[numMappedTriggers++] = mappedN;
                }
            }
        }
    }

    uint32_t ct = currentTrack.load(std::memory_order_relaxed);

    for (int n = 0; n < dataNSamples; ++n)
    {
        if (refractorySamplesRemaining > 0)
        {
            --refractorySamplesRemaining;
        }

        const float data = bufPtr[n];
        bool triggeredHere = false;

        if (trigStreamId == dataStreamId)
        {
            triggeredHere = (std::abs(bufPtr_pulses[n]) > stimThresh && refractorySamplesRemaining == 0);
        }
        else
        {
            while (mappedCursor < numMappedTriggers && mappedTriggerSamples[mappedCursor] < n)
            {
                ++mappedCursor;
            }
            if (mappedCursor < numMappedTriggers && mappedTriggerSamples[mappedCursor] == n)
            {
                triggeredHere = (refractorySamplesRemaining == 0);
                ++mappedCursor;
            }
        }

        if (triggeredHere)
        {
            if (sweepActive)
            {
                trackSpikes(ct, dataStreamId, dataBlockStartSample, dataBlockStartTs, dataSr, true);
            }

            refractorySamplesRemaining = refractorySamples;
            eventReceived.store(true, std::memory_order_release);

            sweepActive = true;
            fifoIndex = 0;
            currentSample = 0;
            ++ct;

            const uint32_t slot = ct % DATA_CACHE_SIZE_TRACKS;
            std::fill_n(dataCache.data() + static_cast<size_t>(slot) * DATA_CACHE_SIZE_SAMPLES,
                        DATA_CACHE_SIZE_SAMPLES,
                        0.0f);
            std::fill(currentSweepSigned.begin(), currentSweepSigned.end(), 0.0f);

            const int64_t trigSampleNum = dataBlockStartSample + n;
            double trigTsSec = -1.0;
            if (!getTimestampForSample(dataStreamId, trigSampleNum, trigTsSec))
            {
                if (dataBlockStartTs >= 0.0)
                {
                    trigTsSec = dataBlockStartTs + static_cast<double>(n) / dataSr;
                }
                else
                {
                    trigTsSec = static_cast<double>(trigSampleNum) / dataSr;
                }
            }

            dataCacheTimestamps[slot] = trigSampleNum;
            dataCacheTriggerTimestampsSec[slot] = trigTsSec;
            dataCacheSampleRates[slot] = dataSr;
            dataCacheStreamIds[slot] = dataStreamId;
            currentTrack.store(ct, std::memory_order_release);
        }

        if (sweepActive)
        {
            const uint32_t slot = ct % DATA_CACHE_SIZE_TRACKS;
            const int64_t sampleNum = dataBlockStartSample + n;
            const int64_t offset = sampleNum - dataCacheTimestamps[slot];

            if (offset < 0)
            {
                trackSpikes(ct, dataStreamId, dataBlockStartSample, dataBlockStartTs, dataSr, true);
                sweepActive = false;
                currentSample = 0;
            }
            else if (offset < DATA_CACHE_SIZE_SAMPLES)
            {
                const size_t idx = static_cast<size_t>(offset);
                dataCache[static_cast<size_t>(slot) * DATA_CACHE_SIZE_SAMPLES + idx] = std::abs(data);
                currentSweepSigned[idx] = data;
                if (static_cast<int>(offset) + 1 > currentSample)
                {
                    currentSample = static_cast<int>(offset) + 1;
                }
            }
            else if (currentSample < DATA_CACHE_SIZE_SAMPLES)
            {
                currentSample = DATA_CACHE_SIZE_SAMPLES;
            }
        }
    }

    publishedCurrentSample.store(currentSample, std::memory_order_release);

    if (sweepActive)
    {
        trackSpikes(ct, dataStreamId, dataBlockStartSample, dataBlockStartTs, dataSr, false);
    }
    trackThreshold();

    std::vector<String> outgoingMessages;
    {
        std::unique_lock<std::mutex> lock(messageQueue_mutex, std::try_to_lock);
        if (lock.owns_lock())
        {
            while (!messages.empty())
            {
                outgoingMessages.push_back(messages.front());
                messages.pop();
            }
            while (!spikes.empty())
            {
                outgoingMessages.push_back(spikes.front());
                spikes.pop();
            }
        }
    }
    for (const auto &msg : outgoingMessages)
    {
        broadcastMessage(msg);
    }
}

void LfpLatencyProcessor::saveRecoveryData(std::unordered_map<std::string, juce::String> *valuesMap)
{
    if (valuesMap == nullptr)
    {
        return;
    }

    const std::lock_guard<std::mutex> lock(savingAndLoadingLock);
    std::cout << "Trying to save " << std::endl;
    File recoveryConfigFile = CoreServices::getSavedStateDirectory().getChildFile("LastLfpLatencyPluginComponents.cfg");
    std::string cfgText = "";

    for (auto it = valuesMap->begin(); it != valuesMap->end(); ++it)
    {
        cfgText += it->first + "[" + it->second.toStdString() + "]\n";
    }

    FileOutputStream output(recoveryConfigFile);

    if (!output.openedOk())
    {
        std::cout << "recoveryConfigFile did not open correctly" << std::endl;
    }
    else
    {
        output.setPosition(0);
        output.truncate();
        output.setNewLineString("\n");
        output.writeText(cfgText, false, false, "\n");
        output.flush();

        if (output.getStatus().failed())
        {
            std::cout << "Error with FileOutoutStream and recoveryConfigFile" << std::endl;
        }
    }
}

void LfpLatencyProcessor::loadRecoveryData(std::unordered_map<std::string, juce::String> *valuesMap)
{
    if (valuesMap == nullptr)
    {
        return;
    }

    File recoveryConfigFile = CoreServices::getSavedStateDirectory().getChildFile("LastLfpLatencyPluginComponents.cfg");
    if (!recoveryConfigFile.existsAsFile())
    {
        return;
    }

    bool load = AlertWindow::showOkCancelBox(AlertWindow::AlertIconType::QuestionIcon, "Load LfpLatency Configurations?", "Would you like to load previous Lfp Latency Configurations?", "Yes", "No");

    if (!load)
    {
        return;
    }

    const std::lock_guard<std::mutex> lock(savingAndLoadingLock);
    std::cout << "Trying to load " << std::endl;

    if (recoveryConfigFile.existsAsFile())
    {
        FileInputStream input(recoveryConfigFile);

        if (!input.openedOk())
        {
            std::cout << "LastLfpLatencyPluginComponents failed to open" << std::endl;
        }
        else
        {
            while (!input.isExhausted())
            {
                juce::String line = input.readNextLine();

                int firstBracket = line.indexOf("[");
                int secondBracket = line.indexOf("]");

                if (!(firstBracket <= 0 || secondBracket <= 0 || firstBracket > secondBracket))
                {
                    std::string itemName = line.substring(0, firstBracket).toStdString();
                    juce::String value = line.substring(firstBracket + 1, secondBracket);

                    (*valuesMap)[itemName] = value;
                }
            }
        }
    }
    else
    {
        std::cout << "Failed to find LastLfpLatencyPluginComponents" << std::endl;
    }
}

void LfpLatencyProcessor::saveCustomParametersToXml(XmlElement *parentElement)
{
}

void LfpLatencyProcessor::loadCustomParametersFromXml(XmlElement *customParamsXml)
{
}

bool LfpLatencyProcessor::checkEventReceived()
{
    return eventReceived.load(std::memory_order_acquire);
}

void LfpLatencyProcessor::resetEventFlag()
{
    eventReceived.store(false, std::memory_order_release);
}

float *LfpLatencyProcessor::getdataCacheLastRow()
{
    const uint32_t slot = currentTrack.load(std::memory_order_acquire) % DATA_CACHE_SIZE_TRACKS;
    return dataCache.data() + static_cast<size_t>(slot) * DATA_CACHE_SIZE_SAMPLES;
}

float *LfpLatencyProcessor::getdataCacheRow(int track)
{
    if (track < 0 || track >= DATA_CACHE_SIZE_TRACKS)
    {
        return nullptr;
    }
    const uint32_t ct = currentTrack.load(std::memory_order_acquire);
    const uint32_t colIndex = ((ct % DATA_CACHE_SIZE_TRACKS) + DATA_CACHE_SIZE_TRACKS - static_cast<uint32_t>(track)) % DATA_CACHE_SIZE_TRACKS;

    return dataCache.data() + static_cast<size_t>(colIndex) * DATA_CACHE_SIZE_SAMPLES;
}

int LfpLatencyProcessor::getLatencyData(int track)
{
    if (track < 0 || track >= DATA_CACHE_SIZE_TRACKS)
    {
        return 0;
    }
    const uint32_t ct = currentTrack.load(std::memory_order_acquire);
    const uint32_t colIndex = ((ct % DATA_CACHE_SIZE_TRACKS) + DATA_CACHE_SIZE_TRACKS - static_cast<uint32_t>(track)) % DATA_CACHE_SIZE_TRACKS;
    return spikeLocation[colIndex];
}

void LfpLatencyProcessor::pushLatencyData(int latency)
{
    const uint32_t slot = currentTrack.load(std::memory_order_relaxed) % DATA_CACHE_SIZE_TRACKS;
    spikeLocation[slot] = latency;
}

float *LfpLatencyProcessor::getdataCache()
{
    return dataCache.data();
}

int LfpLatencyProcessor::getSamplesPerSubsampleWindow()
{
    return samplesPerSubsampleWindow.load(std::memory_order_relaxed);
}

void LfpLatencyProcessor::changeParameter(int parameterID, float value)
{
    switch (parameterID)
    {
    case 1:
        samplesPerSubsampleWindow.store(std::max(1, static_cast<int>(value)), std::memory_order_relaxed);
        break;
    case 2:
        samplesAfterStimulusStart.store(std::clamp(static_cast<int>(value), 0, DATA_CACHE_SIZE_SAMPLES - 1), std::memory_order_relaxed);
        break;
    case 3:
        if (value >= 0)
            triggerChannel_idx.store(static_cast<int>(value), std::memory_order_relaxed);
        break;
    case 4:
        if (value >= 0)
            dataChannel_idx.store(static_cast<int>(value), std::memory_order_relaxed);
        break;
    case 5:
        if (value >= 0.0f)
            stimulus_threshold.store(value, std::memory_order_relaxed);
        break;
    default:
        break;
    }
}

int LfpLatencyProcessor::getParameterInt(int parameterID)
{
    int value = -1;

    if (parameterID == 1)
    {
        value = triggerChannel_idx.load(std::memory_order_relaxed);
    }
    if (parameterID == 2)
    {
        value = dataChannel_idx.load(std::memory_order_relaxed);
    }

    return value;
}

float LfpLatencyProcessor::getParameterFloat(int parameterID)
{
    float value = -1;

    if (parameterID == 1)
    {
        value = lastReceivedDACPulse;
    }
    return value;
}
