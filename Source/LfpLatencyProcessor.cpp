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
      currentSweepSignedTrackId(0),
      dataCacheTimestamps(DATA_CACHE_SIZE_TRACKS, 0),
      dataCacheTriggerTimestampsSec(DATA_CACHE_SIZE_TRACKS, -1.0),
      dataCacheSampleRates(DATA_CACHE_SIZE_TRACKS, 30000.0),
      dataCacheStreamIds(DATA_CACHE_SIZE_TRACKS, 0),
      sweepActive(false),
      multiChannelSweepAbs(static_cast<size_t>(MAX_MONITORED_CHANNELS) * DATA_CACHE_SIZE_SAMPLES, 0.0f),
      multiChannelSweepSigned(static_cast<size_t>(MAX_MONITORED_CHANNELS) * DATA_CACHE_SIZE_SAMPLES, 0.0f),
      eventReceived(false),
      refractorySamplesRemaining(0),
      samplesPerSubsampleWindow(60),
      samplesAfterStimulusStart(0),
      messages()
{
    pulsePalController = std::make_unique<ppController>(this);
    spikeGroups.reserve(100);
    monitoredChannels.reserve(MAX_MONITORED_CHANNELS);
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

void LfpLatencyProcessor::rebuildMonitoredChannelsLocked(uint16_t preferredStreamId)
{
    monitoredChannels.clear();
    monitoredStreamId = 0;

    const int totalChannels = getTotalContinuousChannels();
    if (totalChannels <= 0)
    {
        numMonitoredChannels.store(0, std::memory_order_release);
        return;
    }

    uint16_t targetStreamId = preferredStreamId;
    if (targetStreamId == 0)
    {
        const int curDataIdx = dataChannel_idx.load(std::memory_order_relaxed);
        if (curDataIdx >= 0 && curDataIdx < totalChannels)
        {
            if (const ContinuousChannel *ch = getContinuousChannel(curDataIdx))
            {
                targetStreamId = ch->getStreamId();
            }
        }
    }

    if (targetStreamId == 0)
    {
        if (const ContinuousChannel *ch = getContinuousChannel(0))
        {
            targetStreamId = ch->getStreamId();
        }
    }

    if (targetStreamId == 0)
    {
        numMonitoredChannels.store(0, std::memory_order_release);
        return;
    }

    auto appendChannels = [&](bool electrodeOnly)
    {
        int localCounter = 0;
        for (int idx = 0; idx < totalChannels && static_cast<int>(monitoredChannels.size()) < MAX_MONITORED_CHANNELS; ++idx)
        {
            const ContinuousChannel *ch = getContinuousChannel(idx);
            if (ch == nullptr || ch->getStreamId() != targetStreamId)
            {
                continue;
            }
            const int localIdx = localCounter++;
            if (electrodeOnly && ch->getChannelType() != ContinuousChannel::ELECTRODE)
            {
                continue;
            }
            MonitoredChannelInfo info;
            info.globalIndex = idx;
            info.localIndex = localIdx;
            const std::string chName = ch->getName().toStdString();
            info.name = chName.empty() ? ("CH" + std::to_string(localIdx + 1)) : chName;
            monitoredChannels.push_back(std::move(info));
        }
    };

    appendChannels(true);
    if (monitoredChannels.empty())
    {
        appendChannels(false);
    }

    monitoredStreamId = targetStreamId;
    numMonitoredChannels.store(static_cast<int>(monitoredChannels.size()), std::memory_order_release);
}

int LfpLatencyProcessor::findMonitoredSlotLocked(int globalChannelIndex) const
{
    for (size_t i = 0; i < monitoredChannels.size(); ++i)
    {
        if (monitoredChannels[i].globalIndex == globalChannelIndex)
        {
            return static_cast<int>(i);
        }
    }
    return -1;
}

void LfpLatencyProcessor::updateSettings()
{
    createEventChannels();
    const std::lock_guard<std::mutex> lock(monitoredChannels_mutex);
    rebuildMonitoredChannelsLocked(0);
}

double LfpLatencyProcessor::getActiveDataSampleRate() const
{
    return activeDataSampleRate.load(std::memory_order_relaxed);
}

int LfpLatencyProcessor::getTriggerSourceMode() const
{
    return triggerSourceMode.load(std::memory_order_relaxed);
}

void LfpLatencyProcessor::setTriggerSourceMode(int mode)
{
    triggerSourceMode.store(std::clamp(mode, 0, 1), std::memory_order_relaxed);
}

int LfpLatencyProcessor::getTriggerTtlLine() const
{
    return triggerTtlLine.load(std::memory_order_relaxed);
}

void LfpLatencyProcessor::setTriggerTtlLine(int line)
{
    triggerTtlLine.store(std::clamp(line, 0, 7), std::memory_order_relaxed);
}

float LfpLatencyProcessor::getTriggerRefractoryMs() const
{
    return triggerRefractoryMs.load(std::memory_order_relaxed);
}

void LfpLatencyProcessor::setTriggerRefractoryMs(float ms)
{
    if (std::isfinite(ms))
    {
        triggerRefractoryMs.store(std::clamp(ms, 1.0f, 2000.0f), std::memory_order_relaxed);
    }
}

float LfpLatencyProcessor::getArtifactBlankingMs() const
{
    return artifactBlankingMs.load(std::memory_order_relaxed);
}

void LfpLatencyProcessor::setArtifactBlankingMs(float ms)
{
    if (std::isfinite(ms))
    {
        artifactBlankingMs.store(std::clamp(ms, 0.0f, 50.0f), std::memory_order_relaxed);
    }
}

float LfpLatencyProcessor::getTriggerThreshold() const
{
    return stimulus_threshold.load(std::memory_order_relaxed);
}

void LfpLatencyProcessor::setTriggerThreshold(float v)
{
    if (std::isfinite(v))
    {
        stimulus_threshold.store(std::clamp(v, 0.0f, 1000.0f), std::memory_order_relaxed);
    }
}

int LfpLatencyProcessor::getDataChannelIndex() const
{
    return dataChannel_idx.load(std::memory_order_relaxed);
}

void LfpLatencyProcessor::setDataChannelIndex(int idx)
{
    const int newIdx = std::max(0, idx);
    const int prevIdx = dataChannel_idx.exchange(newIdx, std::memory_order_relaxed);
    if (newIdx != prevIdx)
    {
        const std::lock_guard<std::mutex> lock(monitoredChannels_mutex);
        const int totalCh = getTotalContinuousChannels();
        if (newIdx >= 0 && newIdx < totalCh)
        {
            if (const ContinuousChannel *ch = getContinuousChannel(newIdx))
            {
                if (ch->getStreamId() != monitoredStreamId)
                {
                    rebuildMonitoredChannelsLocked(ch->getStreamId());
                }
            }
        }
        const int monSlot = findMonitoredSlotLocked(newIdx);
        const uint32_t ct = currentTrack.load(std::memory_order_acquire);
        if (monSlot >= 0 && ct > 0)
        {
            const uint32_t trackSlot = ct % DATA_CACHE_SIZE_TRACKS;
            std::copy_n(multiChannelSweepAbs.data() + static_cast<size_t>(monSlot) * DATA_CACHE_SIZE_SAMPLES,
                        DATA_CACHE_SIZE_SAMPLES,
                        dataCache.data() + static_cast<size_t>(trackSlot) * DATA_CACHE_SIZE_SAMPLES);
        }
    }
}

int LfpLatencyProcessor::getTriggerChannelIndex() const
{
    return triggerChannel_idx.load(std::memory_order_relaxed);
}

void LfpLatencyProcessor::setTriggerChannelIndex(int idx)
{
    triggerChannel_idx.store(std::max(0, idx), std::memory_order_relaxed);
}

PersistentUiState LfpLatencyProcessor::getPersistentUiState() const
{
    const std::lock_guard<std::mutex> lock(persistentState_mutex);
    return persistentUiState;
}

void LfpLatencyProcessor::setPersistentUiState(const PersistentUiState &state)
{
    const std::lock_guard<std::mutex> lock(persistentState_mutex);
    persistentUiState = state;
}

uint64_t LfpLatencyProcessor::getStateRevision() const
{
    return stateRevision.load(std::memory_order_acquire);
}

void LfpLatencyProcessor::bumpStateRevision()
{
    stateRevision.fetch_add(1, std::memory_order_acq_rel);
}

bool LfpLatencyProcessor::getUnitWaveformSnapshot(int groupIndex, WaveformSnapshot &out) const
{
    const std::lock_guard<std::mutex> lock(spikeGroups_mutex);
    if (groupIndex < 0 || static_cast<size_t>(groupIndex) >= spikeGroups.size())
    {
        return false;
    }

    const auto &sg = spikeGroups[static_cast<size_t>(groupIndex)];
    out = WaveformSnapshot{};
    out.isUnitAligned = true;
    out.groupIndex = groupIndex;

    if (sg.waveformRingCount <= 0)
    {
        out.sampleRate = getActiveDataSampleRate();
        return false;
    }

    const int count = sg.waveformRingCount;
    const int oldest = (sg.waveformRingHead - count + SpikeGroup::kUnitWaveformRingSize) % SpikeGroup::kUnitWaveformRingSize;

    out.recentTraces.resize(static_cast<size_t>(count));
    out.averageSamples.assign(static_cast<size_t>(SpikeGroup::kUnitWaveformLength), 0.0f);

    for (int i = 0; i < count; ++i)
    {
        const int ringIdx = (oldest + i) % SpikeGroup::kUnitWaveformRingSize;
        const auto &src = sg.waveformRing[static_cast<size_t>(ringIdx)];
        auto &dst = out.recentTraces[static_cast<size_t>(i)];
        dst.assign(src.begin(), src.end());
        for (int k = 0; k < SpikeGroup::kUnitWaveformLength; ++k)
        {
            out.averageSamples[static_cast<size_t>(k)] += src[static_cast<size_t>(k)];
        }
    }

    const float invCount = 1.0f / static_cast<float>(count);
    for (float &v : out.averageSamples)
    {
        v *= invCount;
    }

    out.latestSamples = out.recentTraces.back();
    out.windowStartSample = -SpikeGroup::kUnitWaveformPreSamples;
    out.centerOffset = SpikeGroup::kUnitWaveformPreSamples;
    out.roiStartOffset = 0;
    out.roiEndOffset = SpikeGroup::kUnitWaveformLength - 1;
    out.avgSweepCount = count;
    out.latestSignedPeak = sg.lastWaveformSignedPeak;
    out.latestPeakOffset = SpikeGroup::kUnitWaveformPreSamples;
    out.currentTrack = sg.lastWaveformTrack;
    out.sampleRate = (std::isfinite(sg.lastWaveformSampleRate) && sg.lastWaveformSampleRate > 0.0)
                         ? sg.lastWaveformSampleRate
                         : getActiveDataSampleRate();

    return true;
}

bool LfpLatencyProcessor::getLiveRoiWaveformSnapshot(int centerSample, int halfWindow, WaveformSnapshot &out) const
{
    const uint32_t ct = currentTrack.load(std::memory_order_acquire);
    if (ct == 0 || currentSweepSignedTrackId.load(std::memory_order_acquire) != ct)
    {
        return false;
    }

    const int clampedCenter = std::clamp(centerSample, 0, DATA_CACHE_SIZE_SAMPLES - 1);
    const int hw = std::clamp(halfWindow, 1, 1000);
    const int displayHalf = std::clamp(std::max(hw + std::max(8, hw / 4), 45), 20, 1500);
    const int winStart = std::max(0, clampedCenter - displayHalf);
    const int winEnd = std::min(DATA_CACHE_SIZE_SAMPLES, clampedCenter + displayHalf + 1);
    const int len = winEnd - winStart;
    if (len <= 0)
    {
        return false;
    }

    out.latestSamples.resize(static_cast<size_t>(len));
    std::copy_n(currentSweepSigned.data() + winStart, len, out.latestSamples.begin());

    if (currentSweepSignedTrackId.load(std::memory_order_acquire) != ct || out.latestSamples.empty())
    {
        return false;
    }

    out.isUnitAligned = false;
    out.groupIndex = -1;
    out.averageSamples.clear();
    out.recentTraces.clear();
    out.windowStartSample = winStart;
    out.centerOffset = clampedCenter - winStart;
    out.roiStartOffset = std::clamp(clampedCenter - hw - winStart, 0, len - 1);
    out.roiEndOffset = std::clamp(clampedCenter + hw - winStart + 1, out.roiStartOffset + 1, len);
    out.avgSweepCount = 1;
    out.currentTrack = ct;
    const double rawSr = getActiveDataSampleRate();
    out.sampleRate = (std::isfinite(rawSr) && rawSr > 0.0) ? rawSr : 30000.0;

    float maxAbs = -1.0f;
    out.latestSignedPeak = 0.0f;
    out.latestPeakOffset = -1;
    for (int off = out.roiStartOffset; off < out.roiEndOffset; ++off)
    {
        const float v = out.latestSamples[static_cast<size_t>(off)];
        const float absV = std::abs(v);
        if (absV > maxAbs)
        {
            maxAbs = absV;
            out.latestSignedPeak = v;
            out.latestPeakOffset = off;
        }
    }

    return true;
}

void LfpLatencyProcessor::resetUnitWaveformRing(int groupIndex)
{
    const std::lock_guard<std::mutex> lock(spikeGroups_mutex);
    if (groupIndex >= 0 && static_cast<size_t>(groupIndex) < spikeGroups.size())
    {
        spikeGroups[static_cast<size_t>(groupIndex)].clearWaveforms();
    }
}

bool LfpLatencyProcessor::startAcquisition()
{
    sweepActive = false;
    fifoIndex = 0;
    currentSample = 0;
    publishedCurrentSample.store(0, std::memory_order_release);
    refractorySamplesRemaining = 0;
    numPendingTtlTriggers = 0;
    eventReceived.store(false, std::memory_order_release);
    std::fill(currentSweepSigned.begin(), currentSweepSigned.end(), 0.0f);
    currentSweepSignedTrackId.store(0, std::memory_order_release);
    {
        const std::lock_guard<std::mutex> lock(monitoredChannels_mutex);
        rebuildMonitoredChannelsLocked(0);
        const int monCount = static_cast<int>(monitoredChannels.size());
        if (monCount > 0)
        {
            std::fill_n(multiChannelSweepAbs.begin(), static_cast<size_t>(monCount) * DATA_CACHE_SIZE_SAMPLES, 0.0f);
            std::fill_n(multiChannelSweepSigned.begin(), static_cast<size_t>(monCount) * DATA_CACHE_SIZE_SAMPLES, 0.0f);
        }
    }
    return true;
}

bool LfpLatencyProcessor::stopAcquisition()
{
    sweepActive = false;
    fifoIndex = 0;
    currentSample = 0;
    publishedCurrentSample.store(0, std::memory_order_release);
    refractorySamplesRemaining = 0;
    numPendingTtlTriggers = 0;
    eventReceived.store(false, std::memory_order_release);
    std::fill(currentSweepSigned.begin(), currentSweepSigned.end(), 0.0f);
    currentSweepSignedTrackId.store(0, std::memory_order_release);
    {
        const std::lock_guard<std::mutex> lock(monitoredChannels_mutex);
        const int monCount = static_cast<int>(monitoredChannels.size());
        if (monCount > 0)
        {
            std::fill_n(multiChannelSweepAbs.begin(), static_cast<size_t>(monCount) * DATA_CACHE_SIZE_SAMPLES, 0.0f);
            std::fill_n(multiChannelSweepSigned.begin(), static_cast<size_t>(monCount) * DATA_CACHE_SIZE_SAMPLES, 0.0f);
        }
    }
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
    const int defaultCh = dataChannel_idx.load(std::memory_order_relaxed);
    s.primaryChannel = (templateSpike.primaryChannel >= 0) ? templateSpike.primaryChannel : defaultCh;
    s.templateSpike.primaryChannel = s.primaryChannel;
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
    int primaryCh = -1;
    {
        const std::lock_guard<std::mutex> lock(spikeGroups_mutex);
        if (i < 0 || static_cast<size_t>(i) >= spikeGroups.size())
        {
            return false;
        }
        const auto &sg = spikeGroups[static_cast<size_t>(i)];
        out.templateSpike = sg.templateSpike;
        primaryCh = (sg.primaryChannel >= 0) ? sg.primaryChannel : dataChannel_idx.load(std::memory_order_relaxed);
        out.primaryChannel = primaryCh;
        out.consistentChannelCount = sg.consistentChannelCount;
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
    }
    out.primaryChannelName = getChannelShortName(primaryCh);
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

void LfpLatencyProcessor::setSelectedSpikePrimaryChannel(int globalChannelIndex)
{
    const std::lock_guard<std::mutex> lock(spikeGroups_mutex);
    for (size_t i = 0; i < spikeGroups.size(); ++i)
    {
        if (spikeGroups[i].isActive)
        {
            auto &sg = spikeGroups[i];
            if (sg.primaryChannel != globalChannelIndex)
            {
                sg.primaryChannel = globalChannelIndex;
                sg.templateSpike.primaryChannel = globalChannelIndex;
                sg.channelHitHistory.clear();
                sg.channelStats.clear();
                sg.consistentChannelCount = 0;
            }
            return;
        }
    }
}

void LfpLatencyProcessor::setSpikeGroupPrimaryChannel(int groupIndex, int globalChannelIndex)
{
    const std::lock_guard<std::mutex> lock(spikeGroups_mutex);
    if (groupIndex < 0 || static_cast<size_t>(groupIndex) >= spikeGroups.size())
    {
        return;
    }
    auto &sg = spikeGroups[static_cast<size_t>(groupIndex)];
    if (sg.primaryChannel != globalChannelIndex)
    {
        sg.primaryChannel = globalChannelIndex;
        sg.templateSpike.primaryChannel = globalChannelIndex;
        sg.channelHitHistory.clear();
        sg.channelStats.clear();
        sg.consistentChannelCount = 0;
    }
}

int LfpLatencyProcessor::getMonitoredChannelCount() const
{
    return numMonitoredChannels.load(std::memory_order_acquire);
}

std::string LfpLatencyProcessor::getChannelShortName(int globalChannelIndex) const
{
    if (globalChannelIndex < 0)
    {
        return "--";
    }
    {
        const std::lock_guard<std::mutex> lock(monitoredChannels_mutex);
        for (const auto &ch : monitoredChannels)
        {
            if (ch.globalIndex == globalChannelIndex)
            {
                return ch.name;
            }
        }
    }
    return "CH" + std::to_string(globalChannelIndex + 1);
}

void LfpLatencyProcessor::updateMultiChannelConsistencyLocked(SpikeGroup &curSpikeGroup,
                                                              int primaryGlobalChannel,
                                                              int primaryLatency,
                                                              int crossHalfWindow,
                                                              double sweepSr,
                                                              int monCount)
{
    if (monCount <= 0)
    {
        return;
    }

    const double safeSr = (std::isfinite(sweepSr) && sweepSr > 0.0) ? sweepSr : 30000.0;
    const int hw = std::max(1, crossHalfWindow);
    const int cWinStart = std::clamp(primaryLatency - hw, 0, DATA_CACHE_SIZE_SAMPLES - 1);
    const int cWinEnd = std::clamp(primaryLatency + hw, cWinStart + 1, DATA_CACHE_SIZE_SAMPLES);
    const double uniformStdSamples = std::max(1.0, static_cast<double>(hw) / std::sqrt(3.0));

    float primaryMeanPeak = 0.0f;

    for (int c = 0; c < monCount; ++c)
    {
        const auto &monCh = monitoredChannels[static_cast<size_t>(c)];
        const float *chAbsPtr = multiChannelSweepAbs.data() + static_cast<size_t>(c) * DATA_CACHE_SIZE_SAMPLES;
        auto maxIt = std::max_element(chAbsPtr + cWinStart, chAbsPtr + cWinEnd);
        const float chPeak = *maxIt;
        const int chPeakSample = static_cast<int>(maxIt - chAbsPtr);
        const int lagSamples = chPeakSample - primaryLatency;

        auto &hist = curSpikeGroup.channelHitHistory[monCh.globalIndex];
        hist.push_back({chPeak, lagSamples});
        while (hist.size() > SpikeGroup::kMultiChannelHistoryWindow)
        {
            hist.pop_front();
        }

        const int count = static_cast<int>(hist.size());
        double peakSum = 0.0;
        double lagSum = 0.0;
        for (const auto &obs : hist)
        {
            peakSum += static_cast<double>(obs.peakUv);
            lagSum += static_cast<double>(obs.relativeLagSamples);
        }
        const double meanPeak = (count > 0) ? (peakSum / static_cast<double>(count)) : 0.0;
        const double meanLag = (count > 0) ? (lagSum / static_cast<double>(count)) : 0.0;

        double varSum = 0.0;
        for (const auto &obs : hist)
        {
            const double diff = static_cast<double>(obs.relativeLagSamples) - meanLag;
            varSum += diff * diff;
        }
        const double lagStdSamples = (count > 1) ? std::sqrt(varSum / static_cast<double>(count)) : 0.0;
        const float consistencyScore = (count >= 2)
                                           ? std::clamp(static_cast<float>(1.0 - lagStdSamples / uniformStdSamples), 0.0f, 1.0f)
                                           : (monCh.globalIndex == primaryGlobalChannel ? 1.0f : 0.0f);

        ChannelPeakSummary summary;
        summary.globalChannelIndex = monCh.globalIndex;
        summary.localChannelIndex = monCh.localIndex;
        summary.channelName = monCh.name;
        summary.lastPeakUv = chPeak;
        summary.meanPeakUv = static_cast<float>(meanPeak);
        summary.meanLagMs = static_cast<float>((meanLag * 1000.0) / safeSr);
        summary.lagStdMs = static_cast<float>((lagStdSamples * 1000.0) / safeSr);
        summary.consistencyScore = consistencyScore;
        summary.hitCount = count;
        summary.isPrimary = (monCh.globalIndex == primaryGlobalChannel);
        summary.isConsistent = false;

        if (summary.isPrimary)
        {
            primaryMeanPeak = summary.meanPeakUv;
        }
        curSpikeGroup.channelStats[monCh.globalIndex] = std::move(summary);
    }

    const float ampFloor = std::max(3.0f, std::min(curSpikeGroup.templateSpike.threshold * 0.35f, primaryMeanPeak * 0.20f));
    int consistentCount = 0;
    for (int c = 0; c < monCount; ++c)
    {
        const int gIdx = monitoredChannels[static_cast<size_t>(c)].globalIndex;
        auto it = curSpikeGroup.channelStats.find(gIdx);
        if (it == curSpikeGroup.channelStats.end())
        {
            continue;
        }
        auto &st = it->second;
        if (st.isPrimary)
        {
            st.isConsistent = true;
        }
        else if (st.hitCount >= SpikeGroup::kMinHitsForConsistency &&
                 st.meanPeakUv >= ampFloor &&
                 st.consistencyScore >= 0.65f &&
                 st.lagStdMs <= 0.85f)
        {
            st.isConsistent = true;
        }
        else
        {
            st.isConsistent = false;
        }
        if (st.isConsistent)
        {
            ++consistentCount;
        }
    }
    curSpikeGroup.consistentChannelCount = consistentCount;
}

MultiChannelUnitSnapshot LfpLatencyProcessor::getMultiChannelSnapshot(int fallbackCenterSample, int fallbackHalfWindow)
{
    MultiChannelUnitSnapshot snap;
    snap.viewedChannel = dataChannel_idx.load(std::memory_order_relaxed);
    snap.sampleRate = getActiveDataSampleRate();
    snap.minHitsForConsistency = SpikeGroup::kMinHitsForConsistency;

    const std::lock_guard<std::mutex> sgLock(spikeGroups_mutex);
    const std::lock_guard<std::mutex> mcLock(monitoredChannels_mutex);

    const int monCount = static_cast<int>(monitoredChannels.size());
    if (monCount <= 0)
    {
        return snap;
    }

    int selectedIdx = -1;
    for (size_t i = 0; i < spikeGroups.size(); ++i)
    {
        if (spikeGroups[i].isActive)
        {
            selectedIdx = static_cast<int>(i);
            break;
        }
    }

    snap.unitIndex = selectedIdx;
    int centerSample = std::clamp(fallbackCenterSample, 0, DATA_CACHE_SIZE_SAMPLES - 1);
    int halfWindow = std::max(1, fallbackHalfWindow);

    const SpikeGroup *selectedGroup = nullptr;
    if (selectedIdx >= 0)
    {
        selectedGroup = &spikeGroups[static_cast<size_t>(selectedIdx)];
        snap.primaryChannel = (selectedGroup->primaryChannel >= 0) ? selectedGroup->primaryChannel : snap.viewedChannel;
        centerSample = std::clamp(selectedGroup->templateSpike.spikeSampleLatency, 0, DATA_CACHE_SIZE_SAMPLES - 1);
        halfWindow = std::max(1, selectedGroup->templateSpike.windowSize);
    }

    const int winStart = std::clamp(centerSample - halfWindow, 0, DATA_CACHE_SIZE_SAMPLES - 1);
    const int winEnd = std::clamp(centerSample + halfWindow, winStart + 1, DATA_CACHE_SIZE_SAMPLES);
    const bool hasSweepData = (currentTrack.load(std::memory_order_acquire) > 0);

    snap.allChannels.reserve(static_cast<size_t>(monCount));
    float maxPeakFound = -1.0f;
    int maxPeakIdx = -1;

    for (int c = 0; c < monCount; ++c)
    {
        const auto &monCh = monitoredChannels[static_cast<size_t>(c)];
        ChannelPeakSummary item;
        item.globalChannelIndex = monCh.globalIndex;
        item.localChannelIndex = monCh.localIndex;
        item.channelName = monCh.name;
        item.isViewed = (monCh.globalIndex == snap.viewedChannel);
        item.isPrimary = (selectedGroup != nullptr && monCh.globalIndex == snap.primaryChannel);

        bool populatedFromStats = false;
        if (selectedGroup != nullptr)
        {
            auto it = selectedGroup->channelStats.find(monCh.globalIndex);
            if (it != selectedGroup->channelStats.end() && it->second.hitCount > 0)
            {
                item = it->second;
                item.channelName = monCh.name;
                item.isViewed = (monCh.globalIndex == snap.viewedChannel);
                item.isPrimary = (monCh.globalIndex == snap.primaryChannel);
                populatedFromStats = true;
                snap.hitCount = std::max(snap.hitCount, item.hitCount);
            }
        }

        if (!populatedFromStats && hasSweepData)
        {
            const float *chAbsPtr = multiChannelSweepAbs.data() + static_cast<size_t>(c) * DATA_CACHE_SIZE_SAMPLES;
            const float peak = *std::max_element(chAbsPtr + winStart, chAbsPtr + winEnd);
            item.lastPeakUv = peak;
            item.meanPeakUv = peak;
        }

        const float rankVal = populatedFromStats ? item.meanPeakUv : item.lastPeakUv;
        if (rankVal > maxPeakFound && rankVal > 0.0f)
        {
            maxPeakFound = rankVal;
            maxPeakIdx = c;
        }

        snap.allChannels.push_back(std::move(item));
    }

    if (maxPeakIdx >= 0 && maxPeakIdx < static_cast<int>(snap.allChannels.size()))
    {
        snap.allChannels[static_cast<size_t>(maxPeakIdx)].isMaxPeak = true;
    }

    for (const auto &ch : snap.allChannels)
    {
        if (ch.isConsistent)
        {
            snap.consistentChannels.push_back(ch);
        }
    }

    std::sort(snap.consistentChannels.begin(), snap.consistentChannels.end(), [](const ChannelPeakSummary &a, const ChannelPeakSummary &b)
              {
                  if (a.meanPeakUv != b.meanPeakUv)
                      return a.meanPeakUv > b.meanPeakUv;
                  return a.localChannelIndex < b.localChannelIndex;
              });

    return snap;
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
        int monitoredSlot = -1;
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

        std::unique_lock<std::mutex> mcLock(monitoredChannels_mutex, std::defer_lock);
        if (forceLock)
        {
            mcLock.lock();
        }
        else if (!mcLock.try_lock())
        {
            return;
        }

        const int monCount = static_cast<int>(monitoredChannels.size());
        const int activeDataCh = dataChannel_idx.load(std::memory_order_relaxed);
        const uint32_t trackSlot = ct % DATA_CACHE_SIZE_TRACKS;
        const float *defaultTrackPtr = dataCache.data() + static_cast<size_t>(trackSlot) * DATA_CACHE_SIZE_SAMPLES;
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
            const int crossHalfWindow = std::max(windowSize, std::max(30, static_cast<int>(std::lround(sweepSr * 0.003))));
            const int latency = std::clamp(templateSpike.spikeSampleLatency, 0, DATA_CACHE_SIZE_SAMPLES - 1);
            const int winStart = std::max(0, latency - windowSize);
            const int winEnd = std::min(DATA_CACHE_SIZE_SAMPLES, latency + windowSize);
            const int evalEnd = forceLock ? winEnd : std::min(DATA_CACHE_SIZE_SAMPLES, latency + crossHalfWindow);

            if (winStart >= winEnd || currentSample < evalEnd || curSpikeGroup.lastEvaluatedTrack == ct)
            {
                continue;
            }
            curSpikeGroup.lastEvaluatedTrack = ct;

            const int primaryCh = (curSpikeGroup.primaryChannel >= 0) ? curSpikeGroup.primaryChannel : activeDataCh;
            const int primarySlot = findMonitoredSlotLocked(primaryCh);
            const float *trackPtr = (primarySlot >= 0)
                                        ? (multiChannelSweepAbs.data() + static_cast<size_t>(primarySlot) * DATA_CACHE_SIZE_SAMPLES)
                                        : defaultTrackPtr;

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
                newSpike.primaryChannel = primaryCh;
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
                const float *unitSignedSweep = (primarySlot >= 0 && primarySlot < MAX_MONITORED_CHANNELS)
                                                   ? (multiChannelSweepSigned.data() + static_cast<size_t>(primarySlot) * DATA_CACHE_SIZE_SAMPLES)
                                                   : currentSweepSigned.data();
                curSpikeGroup.pushWaveform(unitSignedSweep, DATA_CACHE_SIZE_SAMPLES, newSpike.spikeSampleLatency, sweepSr, ct);
                templateSpike.spikeSampleLatency = newSpike.spikeSampleLatency;
                templateSpike.primaryChannel = primaryCh;
                spikeDetected = true;

                if (monCount > 0)
                {
                    updateMultiChannelConsistencyLocked(curSpikeGroup,
                                                        primaryCh,
                                                        newSpike.spikeSampleLatency,
                                                        crossHalfWindow,
                                                        sweepSr,
                                                        monCount);
                }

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
                         << ",\"primaryChannel\":" << newSpike.primaryChannel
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
                det.monitoredSlot = primarySlot;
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
                const float *signedSource = (det.monitoredSlot >= 0 && det.monitoredSlot < MAX_MONITORED_CHANNELS)
                                                ? (multiChannelSweepSigned.data() + static_cast<size_t>(det.monitoredSlot) * DATA_CACHE_SIZE_SAMPLES)
                                                : currentSweepSigned.data();

                for (int s = 0; s < totalSamples; ++s)
                {
                    const int sweepSample = det.spikeSampleLatency - preSamples + s;
                    const float val = (sweepSample >= 0 && sweepSample < DATA_CACHE_SIZE_SAMPLES)
                                          ? signedSource[static_cast<size_t>(sweepSample)]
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

void LfpLatencyProcessor::handleTTLEvent(TTLEventPtr event)
{
    if (event == nullptr || !event->getState() || activeProcessDataNSamples <= 0)
    {
        return;
    }

    if (static_cast<int>(event->getLine()) != triggerTtlLine.load(std::memory_order_relaxed))
    {
        return;
    }

    int mappedN = 0;
    if (event->getStreamId() == activeProcessDataStreamId)
    {
        mappedN = static_cast<int>(event->getSampleNumber() - activeProcessDataBlockStartSample);
    }
    else
    {
        const uint16_t evStreamId = event->getStreamId();
        const DataStream *evStream = getDataStream(evStreamId);
        const double evBlockTs = getFirstTimestampForBlock(evStreamId);
        const int64_t evBlockStartSample = getFirstSampleNumberForBlock(evStreamId);
        const int evNSamples = std::max(1, static_cast<int>(getNumSamplesInBlock(evStreamId)));
        const double rawEvSr = (evStream != nullptr) ? static_cast<double>(evStream->getSampleRate()) : 0.0;
        const double evSr = (std::isfinite(rawEvSr) && rawEvSr > 0.0) ? rawEvSr : activeProcessDataSr;

        if (evBlockTs >= 0.0 && activeProcessDataBlockStartTs >= 0.0)
        {
            double evTs = 0.0;
            if (!getTimestampForSample(evStreamId, event->getSampleNumber(), evTs))
            {
                evTs = evBlockTs + static_cast<double>(event->getSampleNumber() - evBlockStartSample) / evSr;
            }
            mappedN = static_cast<int>(std::llround((evTs - activeProcessDataBlockStartTs) * activeProcessDataSr));
        }
        else
        {
            const int64_t rel = event->getSampleNumber() - evBlockStartSample;
            mappedN = static_cast<int>((rel * activeProcessDataNSamples) / evNSamples);
        }
    }

    mappedN = std::clamp(mappedN, 0, activeProcessDataNSamples - 1);
    if (numPendingTtlTriggers < pendingTtlTriggerSamples.size())
    {
        pendingTtlTriggerSamples[numPendingTtlTriggers++] = mappedN;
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
    if (numChannels <= 0 || dataIdx < 0 || dataIdx >= numChannels)
    {
        return;
    }

    const ContinuousChannel *dataChan = getContinuousChannel(dataIdx);
    if (dataChan == nullptr)
    {
        return;
    }

    const uint16_t dataStreamId = dataChan->getStreamId();
    const DataStream *dataStream = getDataStream(dataStreamId);
    if (dataStream == nullptr)
    {
        return;
    }

    const int trigMode = triggerSourceMode.load(std::memory_order_relaxed);
    const int trigIdx = triggerChannel_idx.load(std::memory_order_relaxed);
    const ContinuousChannel *trigChan = nullptr;
    uint16_t trigStreamId = dataStreamId;
    const DataStream *trigStream = nullptr;
    const float *bufPtr_pulses = nullptr;

    if (trigMode == static_cast<int>(TriggerSourceMode::AnalogThreshold))
    {
        if (trigIdx < 0 || trigIdx >= numChannels)
        {
            return;
        }
        trigChan = getContinuousChannel(trigIdx);
        if (trigChan == nullptr)
        {
            return;
        }
        trigStreamId = trigChan->getStreamId();
        trigStream = getDataStream(trigStreamId);
        if (trigStream == nullptr)
        {
            return;
        }
        bufPtr_pulses = buffer.getReadPointer(trigIdx);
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

    std::array<const float *, MAX_MONITORED_CHANNELS> monBufPtrs{};
    int monCount = 0;
    {
        std::unique_lock<std::mutex> mcLock(monitoredChannels_mutex, std::try_to_lock);
        if (mcLock.owns_lock())
        {
            if (monitoredStreamId != dataStreamId || monitoredChannels.empty())
            {
                rebuildMonitoredChannelsLocked(dataStreamId);
            }
            const int available = static_cast<int>(monitoredChannels.size());
            for (int c = 0; c < available && c < MAX_MONITORED_CHANNELS; ++c)
            {
                const int gIdx = monitoredChannels[static_cast<size_t>(c)].globalIndex;
                if (gIdx >= 0 && gIdx < numChannels)
                {
                    monBufPtrs[static_cast<size_t>(c)] = buffer.getReadPointer(gIdx);
                }
            }
            monCount = std::min(available, MAX_MONITORED_CHANNELS);
        }
    }

    const int refractorySamples = std::max(1, static_cast<int>(std::llround(dataSr * static_cast<double>(triggerRefractoryMs.load(std::memory_order_relaxed)) / 1000.0)));
    const float stimThresh = stimulus_threshold.load(std::memory_order_relaxed);
    const float *bufPtr = buffer.getReadPointer(dataIdx);

    std::array<int, 32> mappedTriggerSamples{};
    size_t numMappedTriggers = 0;

    if (trigMode == static_cast<int>(TriggerSourceMode::DigitalTTL))
    {
        numPendingTtlTriggers = 0;
        activeProcessDataStreamId = dataStreamId;
        activeProcessDataBlockStartSample = dataBlockStartSample;
        activeProcessDataBlockStartTs = dataBlockStartTs;
        activeProcessDataSr = dataSr;
        activeProcessDataNSamples = dataNSamples;
        checkForEvents(false);
        activeProcessDataNSamples = 0;

        if (numPendingTtlTriggers > 1)
        {
            std::sort(pendingTtlTriggerSamples.data(), pendingTtlTriggerSamples.data() + numPendingTtlTriggers);
            const int *uniqueEnd = std::unique(pendingTtlTriggerSamples.data(), pendingTtlTriggerSamples.data() + numPendingTtlTriggers);
            numPendingTtlTriggers = static_cast<size_t>(uniqueEnd - pendingTtlTriggerSamples.data());
        }
    }
    else if (trigStreamId != dataStreamId)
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

    const int *trigList = nullptr;
    size_t numTrigs = 0;
    size_t trigCursor = 0;
    const bool useTrigList = (trigMode == static_cast<int>(TriggerSourceMode::DigitalTTL)) || (trigStreamId != dataStreamId);

    if (trigMode == static_cast<int>(TriggerSourceMode::DigitalTTL))
    {
        trigList = pendingTtlTriggerSamples.data();
        numTrigs = numPendingTtlTriggers;
    }
    else if (trigStreamId != dataStreamId)
    {
        trigList = mappedTriggerSamples.data();
        numTrigs = numMappedTriggers;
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

        if (!useTrigList)
        {
            triggeredHere = (std::abs(bufPtr_pulses[n]) > stimThresh && refractorySamplesRemaining == 0);
        }
        else
        {
            while (trigCursor < numTrigs && trigList[trigCursor] < n)
            {
                ++trigCursor;
            }
            if (trigCursor < numTrigs && trigList[trigCursor] == n)
            {
                triggeredHere = (refractorySamplesRemaining == 0);
                ++trigCursor;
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
            if (monCount > 0)
            {
                std::fill_n(multiChannelSweepAbs.begin(), static_cast<size_t>(monCount) * DATA_CACHE_SIZE_SAMPLES, 0.0f);
                std::fill_n(multiChannelSweepSigned.begin(), static_cast<size_t>(monCount) * DATA_CACHE_SIZE_SAMPLES, 0.0f);
            }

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
            currentSweepSignedTrackId.store(ct, std::memory_order_release);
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
                for (int c = 0; c < monCount; ++c)
                {
                    if (const float *chPtr = monBufPtrs[static_cast<size_t>(c)])
                    {
                        const float v = chPtr[n];
                        const size_t chOff = static_cast<size_t>(c) * DATA_CACHE_SIZE_SAMPLES + idx;
                        multiChannelSweepSigned[chOff] = v;
                        multiChannelSweepAbs[chOff] = std::abs(v);
                    }
                }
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
    if (parentElement == nullptr)
    {
        return;
    }

    PersistentUiState uiState;
    {
        const std::lock_guard<std::mutex> lock(persistentState_mutex);
        uiState = persistentUiState;
    }

    if (pulsePalController)
    {
        uiState.stimulusVoltage = pulsePalController->getStimulusVoltage();
        uiState.stimulusVoltageMin = pulsePalController->getMinStimulusVoltage();
        uiState.stimulusVoltageMax = pulsePalController->getMaxStimulusVoltage();
    }

    XmlElement *settingsXml = parentElement->createNewChildElement("APTRACK_SETTINGS");
    settingsXml->setAttribute("version", 2);
    settingsXml->setAttribute("dataChannel", getDataChannelIndex());
    settingsXml->setAttribute("triggerChannel", getTriggerChannelIndex());
    settingsXml->setAttribute("triggerMode", getTriggerSourceMode());
    settingsXml->setAttribute("triggerTtlLine", getTriggerTtlLine());
    settingsXml->setAttribute("triggerThreshold", static_cast<double>(getTriggerThreshold()));
    settingsXml->setAttribute("triggerRefractoryMs", static_cast<double>(getTriggerRefractoryMs()));
    settingsXml->setAttribute("artifactBlankingMs", static_cast<double>(getArtifactBlankingMs()));
    settingsXml->setAttribute("trackingIncreaseRate", static_cast<double>(trackingIncreaseRate.load(std::memory_order_relaxed)));
    settingsXml->setAttribute("trackingDecreaseRate", static_cast<double>(trackingDecreaseRate.load(std::memory_order_relaxed)));

    settingsXml->setAttribute("lowImageThreshold", static_cast<double>(uiState.lowImageThreshold));
    settingsXml->setAttribute("highImageThreshold", static_cast<double>(uiState.highImageThreshold));
    settingsXml->setAttribute("detectionThreshold", static_cast<double>(uiState.detectionThreshold));
    settingsXml->setAttribute("extendedColorScale", uiState.extendedColorScale ? 1 : 0);
    settingsXml->setAttribute("colorStyle", uiState.colorStyle);
    settingsXml->setAttribute("searchBoxLocation", uiState.searchBoxLocation);
    settingsXml->setAttribute("searchBoxWidth", uiState.searchBoxWidth);
    settingsXml->setAttribute("subsamplesPerWindow", uiState.subsamplesPerWindow);
    settingsXml->setAttribute("startingSample", uiState.startingSample);
    settingsXml->setAttribute("stimulusVoltage", static_cast<double>(uiState.stimulusVoltage));
    settingsXml->setAttribute("stimulusVoltageMin", static_cast<double>(uiState.stimulusVoltageMin));
    settingsXml->setAttribute("stimulusVoltageMax", static_cast<double>(uiState.stimulusVoltageMax));
    settingsXml->setAttribute("stimuli", uiState.stimuli);

    XmlElement *groupsXml = parentElement->createNewChildElement("SPIKE_GROUPS");
    const std::lock_guard<std::mutex> lock(spikeGroups_mutex);
    for (const auto &sg : spikeGroups)
    {
        XmlElement *groupEl = groupsXml->createNewChildElement("GROUP");
        groupEl->setAttribute("latency", sg.templateSpike.spikeSampleLatency);
        groupEl->setAttribute("windowSize", sg.templateSpike.windowSize);
        groupEl->setAttribute("threshold", static_cast<double>(sg.templateSpike.threshold));
        groupEl->setAttribute("isActive", sg.isActive ? 1 : 0);
        groupEl->setAttribute("isTracking", sg.isTracking ? 1 : 0);
        groupEl->setAttribute("stimulusVoltage50pct", static_cast<double>(sg.stimulusVoltage50pct));
    }
}

void LfpLatencyProcessor::loadCustomParametersFromXml(XmlElement *customParamsXml)
{
    if (customParamsXml == nullptr)
    {
        return;
    }

    if (XmlElement *settingsXml = customParamsXml->getChildByName("APTRACK_SETTINGS"))
    {
        if (settingsXml->hasAttribute("dataChannel"))
        {
            setDataChannelIndex(settingsXml->getIntAttribute("dataChannel", 0));
        }
        if (settingsXml->hasAttribute("triggerChannel"))
        {
            setTriggerChannelIndex(settingsXml->getIntAttribute("triggerChannel", 0));
        }
        if (settingsXml->hasAttribute("triggerMode"))
        {
            setTriggerSourceMode(settingsXml->getIntAttribute("triggerMode", 0));
        }
        if (settingsXml->hasAttribute("triggerTtlLine"))
        {
            setTriggerTtlLine(settingsXml->getIntAttribute("triggerTtlLine", 0));
        }
        if (settingsXml->hasAttribute("triggerThreshold"))
        {
            setTriggerThreshold(static_cast<float>(settingsXml->getDoubleAttribute("triggerThreshold", 2.5)));
        }
        if (settingsXml->hasAttribute("triggerRefractoryMs"))
        {
            setTriggerRefractoryMs(static_cast<float>(settingsXml->getDoubleAttribute("triggerRefractoryMs", 200.0)));
        }
        if (settingsXml->hasAttribute("artifactBlankingMs"))
        {
            setArtifactBlankingMs(static_cast<float>(settingsXml->getDoubleAttribute("artifactBlankingMs", 5.0)));
        }
        if (settingsXml->hasAttribute("trackingIncreaseRate"))
        {
            const float inc = static_cast<float>(settingsXml->getDoubleAttribute("trackingIncreaseRate", 0.01));
            if (std::isfinite(inc))
            {
                trackingIncreaseRate.store(std::clamp(inc, 0.0f, 0.1f), std::memory_order_relaxed);
            }
        }
        if (settingsXml->hasAttribute("trackingDecreaseRate"))
        {
            const float dec = static_cast<float>(settingsXml->getDoubleAttribute("trackingDecreaseRate", 0.01));
            if (std::isfinite(dec))
            {
                trackingDecreaseRate.store(std::clamp(dec, 0.0f, 0.1f), std::memory_order_relaxed);
            }
        }

        PersistentUiState uiState = getPersistentUiState();

        const float rawLow = static_cast<float>(settingsXml->getDoubleAttribute("lowImageThreshold", uiState.lowImageThreshold));
        const float rawHigh = static_cast<float>(settingsXml->getDoubleAttribute("highImageThreshold", uiState.highImageThreshold));
        float low = std::isfinite(rawLow) ? std::max(0.0f, rawLow) : 5.0f;
        float high = std::isfinite(rawHigh) ? std::max(0.0f, rawHigh) : 80.0f;
        if (low > high)
        {
            std::swap(low, high);
        }
        const float rawDet = static_cast<float>(settingsXml->getDoubleAttribute("detectionThreshold", uiState.detectionThreshold));
        const float det = std::isfinite(rawDet) ? std::clamp(rawDet, low, high) : std::clamp(20.0f, low, high);

        uiState.lowImageThreshold = low;
        uiState.highImageThreshold = high;
        uiState.detectionThreshold = det;
        uiState.extendedColorScale = settingsXml->getBoolAttribute("extendedColorScale", uiState.extendedColorScale);
        uiState.colorStyle = std::clamp(settingsXml->getIntAttribute("colorStyle", uiState.colorStyle), 1, 8);
        uiState.searchBoxLocation = std::clamp(settingsXml->getIntAttribute("searchBoxLocation", uiState.searchBoxLocation), 0, DATA_CACHE_SIZE_SAMPLES - 1);
        uiState.searchBoxWidth = std::clamp(settingsXml->getIntAttribute("searchBoxWidth", uiState.searchBoxWidth), 1, 1000);
        uiState.subsamplesPerWindow = std::max(1, settingsXml->getIntAttribute("subsamplesPerWindow", uiState.subsamplesPerWindow));
        uiState.startingSample = std::clamp(settingsXml->getIntAttribute("startingSample", uiState.startingSample), 0, DATA_CACHE_SIZE_SAMPLES - 1);

        samplesPerSubsampleWindow.store(uiState.subsamplesPerWindow, std::memory_order_relaxed);
        samplesAfterStimulusStart.store(uiState.startingSample, std::memory_order_relaxed);

        const float rawMinV = static_cast<float>(settingsXml->getDoubleAttribute("stimulusVoltageMin", uiState.stimulusVoltageMin));
        const float rawMaxV = static_cast<float>(settingsXml->getDoubleAttribute("stimulusVoltageMax", uiState.stimulusVoltageMax));
        float minV = std::isfinite(rawMinV) ? std::clamp(rawMinV, 0.0f, 10.0f) : 0.5f;
        float maxV = std::isfinite(rawMaxV) ? std::clamp(rawMaxV, 0.0f, 10.0f) : 10.0f;
        if (minV > maxV)
        {
            std::swap(minV, maxV);
        }
        const float rawStimV = static_cast<float>(settingsXml->getDoubleAttribute("stimulusVoltage", uiState.stimulusVoltage));
        const float safeCap = std::min(maxV, 4.0f);
        float stimV = std::isfinite(rawStimV) ? rawStimV : minV;
        if (minV <= safeCap)
        {
            stimV = std::clamp(stimV, minV, safeCap);
        }
        else
        {
            stimV = safeCap;
        }

        uiState.stimulusVoltageMin = minV;
        uiState.stimulusVoltageMax = maxV;
        uiState.stimulusVoltage = stimV;
        uiState.stimuli = std::clamp(settingsXml->getIntAttribute("stimuli", uiState.stimuli), 1, 10);

        setPersistentUiState(uiState);

        if (pulsePalController)
        {
            pulsePalController->setMinStimulusVoltage(0.0f);
            pulsePalController->setMaxStimulusVoltage(maxV);
            pulsePalController->setMinStimulusVoltage(minV);
            pulsePalController->setStimulusVoltage(stimV);
        }
    }

    if (XmlElement *groupsXml = customParamsXml->getChildByName("SPIKE_GROUPS"))
    {
        const std::lock_guard<std::mutex> lock(spikeGroups_mutex);
        spikeGroups.clear();
        bool hasActive = false;
        bool hasTracking = false;

        for (auto *groupEl : groupsXml->getChildWithTagNameIterator("GROUP"))
        {
            SpikeGroup sg;
            sg.templateSpike.spikeSampleLatency = std::clamp(groupEl->getIntAttribute("latency", 150), 0, DATA_CACHE_SIZE_SAMPLES - 1);
            sg.templateSpike.windowSize = std::clamp(groupEl->getIntAttribute("windowSize", 30), 1, 1000);
            const float thresh = static_cast<float>(groupEl->getDoubleAttribute("threshold", 20.0));
            sg.templateSpike.threshold = std::isfinite(thresh) ? std::max(0.0f, thresh) : 20.0f;

            const bool wantActive = groupEl->getBoolAttribute("isActive", false);
            sg.isActive = wantActive && !hasActive;
            if (sg.isActive)
            {
                hasActive = true;
            }

            const bool wantTracking = groupEl->getBoolAttribute("isTracking", false);
            sg.isTracking = wantTracking && !hasTracking;
            if (sg.isTracking)
            {
                hasTracking = true;
            }

            const float v50 = static_cast<float>(groupEl->getDoubleAttribute("stimulusVoltage50pct", -1.0));
            sg.stimulusVoltage50pct = std::isfinite(v50) ? v50 : -1.0f;

            spikeGroups.push_back(std::move(sg));
        }
    }

    bumpStateRevision();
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
            setTriggerChannelIndex(static_cast<int>(value));
        break;
    case 4:
        if (value >= 0)
            setDataChannelIndex(static_cast<int>(value));
        break;
    case 5:
        if (std::isfinite(value) && value >= 0.0f)
            setTriggerThreshold(value);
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
