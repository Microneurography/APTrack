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

int LfpLatencyProcessor::getTriggerSourceMode() const
{
    return triggerSourceMode.load(std::memory_order_relaxed);
}

void LfpLatencyProcessor::setTriggerSourceMode(int mode)
{
    const int clamped = std::clamp(mode, 0, 1);
    const int prev = triggerSourceMode.exchange(clamped, std::memory_order_relaxed);
    if (prev != clamped && clamped == static_cast<int>(TriggerSourceMode::DigitalTTL))
    {
        cancelTriggerNoiseCalibration();
    }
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

float LfpLatencyProcessor::computeNiceTriggerMax(float rawMax)
{
    if (!std::isfinite(rawMax) || rawMax <= 1.0f)
    {
        return 1.0f;
    }

    const float clamped = std::clamp(rawMax, 1.0f, 100000.0f);
    const float exponent = std::floor(std::log10(clamped));
    const float base = std::pow(10.0f, exponent);
    const float mantissa = clamped / base;

    float step = 10.0f;
    if (mantissa <= 1.0f)
    {
        step = 1.0f;
    }
    else if (mantissa <= 2.0f)
    {
        step = 2.0f;
    }
    else if (mantissa <= 2.5f)
    {
        step = 2.5f;
    }
    else if (mantissa <= 5.0f)
    {
        step = 5.0f;
    }

    return std::clamp(step * base, 1.0f, 100000.0f);
}

float LfpLatencyProcessor::getTriggerThreshold() const
{
    return stimulus_threshold.load(std::memory_order_relaxed);
}

void LfpLatencyProcessor::setTriggerThreshold(float v)
{
    if (std::isfinite(v))
    {
        const float clamped = std::clamp(v, 0.01f, 100000.0f);
        stimulus_threshold.store(clamped, std::memory_order_relaxed);
        const float currentMax = suggestedTriggerMax.load(std::memory_order_relaxed);
        if (clamped > currentMax)
        {
            suggestedTriggerMax.store(computeNiceTriggerMax(clamped * 1.25f), std::memory_order_relaxed);
        }
    }
}

float LfpLatencyProcessor::getSuggestedTriggerMax() const
{
    return suggestedTriggerMax.load(std::memory_order_relaxed);
}

void LfpLatencyProcessor::setSuggestedTriggerMax(float maxVal)
{
    if (std::isfinite(maxVal) && maxVal > 0.0f)
    {
        const float thresh = stimulus_threshold.load(std::memory_order_relaxed);
        const float effective = std::max(maxVal, thresh);
        suggestedTriggerMax.store(std::clamp(effective, 1.0f, 100000.0f), std::memory_order_relaxed);
    }
}

bool LfpLatencyProcessor::getAutoCalibrateTriggerOnStart() const
{
    return autoCalibrateTriggerOnStart.load(std::memory_order_relaxed);
}

void LfpLatencyProcessor::setAutoCalibrateTriggerOnStart(bool enabled)
{
    autoCalibrateTriggerOnStart.store(enabled, std::memory_order_relaxed);
}

void LfpLatencyProcessor::startTriggerNoiseCalibration(float durationSec)
{
    if (triggerSourceMode.load(std::memory_order_relaxed) == static_cast<int>(TriggerSourceMode::DigitalTTL))
    {
        return;
    }

    const float clampedSec = std::isfinite(durationSec) ? std::clamp(durationSec, 0.5f, 10.0f) : 2.0f;
    triggerCalibrationDurationSec.store(clampedSec, std::memory_order_relaxed);
    triggerCalibrationProgress.store(0.0f, std::memory_order_relaxed);

    if (acquisitionActive.load(std::memory_order_acquire))
    {
        triggerCalibrationResetRequested.store(true, std::memory_order_release);
        triggerCalibrationState.store(static_cast<int>(TriggerCalibrationState::SamplingNoise), std::memory_order_release);
    }
    else
    {
        triggerCalibrationState.store(static_cast<int>(TriggerCalibrationState::Armed), std::memory_order_release);
    }
}

void LfpLatencyProcessor::cancelTriggerNoiseCalibration()
{
    triggerCalibrationResetRequested.store(false, std::memory_order_release);
    triggerCalibrationProgress.store(0.0f, std::memory_order_relaxed);
    triggerCalibrationState.store(static_cast<int>(TriggerCalibrationState::Idle), std::memory_order_release);
}

TriggerCalibrationSnapshot LfpLatencyProcessor::getTriggerCalibrationSnapshot() const
{
    TriggerCalibrationSnapshot snap;
    snap.state = static_cast<TriggerCalibrationState>(triggerCalibrationState.load(std::memory_order_acquire));
    snap.progress = triggerCalibrationProgress.load(std::memory_order_relaxed);
    snap.calibratedThreshold = stimulus_threshold.load(std::memory_order_relaxed);
    snap.suggestedMax = suggestedTriggerMax.load(std::memory_order_relaxed);
    snap.noisePeakAbs = lastTriggerNoisePeakAbs.load(std::memory_order_relaxed);
    snap.noiseStdAbs = lastTriggerNoiseStdAbs.load(std::memory_order_relaxed);
    snap.observedPeakAbs = observedTriggerPeakAbs.load(std::memory_order_relaxed);
    snap.autoCalibrateOnStart = autoCalibrateTriggerOnStart.load(std::memory_order_relaxed);
    snap.calibrationRevision = triggerCalibrationRevision.load(std::memory_order_acquire);
    return snap;
}

int LfpLatencyProcessor::getDataChannelIndex() const
{
    return dataChannel_idx.load(std::memory_order_relaxed);
}

void LfpLatencyProcessor::setDataChannelIndex(int idx)
{
    dataChannel_idx.store(std::max(0, idx), std::memory_order_relaxed);
}

int LfpLatencyProcessor::getTriggerChannelIndex() const
{
    return triggerChannel_idx.load(std::memory_order_relaxed);
}

void LfpLatencyProcessor::setTriggerChannelIndex(int idx)
{
    const int clamped = std::max(0, idx);
    const int prev = triggerChannel_idx.exchange(clamped, std::memory_order_relaxed);
    if (prev != clamped)
    {
        observedTriggerPeakAbs.store(-1.0f, std::memory_order_relaxed);
        lastTriggerNoisePeakAbs.store(-1.0f, std::memory_order_relaxed);
        lastTriggerNoiseStdAbs.store(0.0f, std::memory_order_relaxed);
        if (triggerCalibrationState.load(std::memory_order_acquire) == static_cast<int>(TriggerCalibrationState::SamplingNoise))
        {
            triggerCalibrationResetRequested.store(true, std::memory_order_release);
            triggerCalibrationProgress.store(0.0f, std::memory_order_relaxed);
        }
    }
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

    observedTriggerPeakAbs.store(-1.0f, std::memory_order_relaxed);
    acquisitionActive.store(true, std::memory_order_release);

    const bool isAnalog = (triggerSourceMode.load(std::memory_order_relaxed) == static_cast<int>(TriggerSourceMode::AnalogThreshold));
    const auto prevState = static_cast<TriggerCalibrationState>(triggerCalibrationState.load(std::memory_order_acquire));
    if (isAnalog && (autoCalibrateTriggerOnStart.load(std::memory_order_relaxed) || prevState == TriggerCalibrationState::Armed))
    {
        triggerCalibrationProgress.store(0.0f, std::memory_order_relaxed);
        triggerCalibrationResetRequested.store(true, std::memory_order_release);
        triggerCalibrationState.store(static_cast<int>(TriggerCalibrationState::SamplingNoise), std::memory_order_release);
    }
    else if (prevState == TriggerCalibrationState::SamplingNoise || prevState == TriggerCalibrationState::Armed)
    {
        triggerCalibrationResetRequested.store(false, std::memory_order_release);
        triggerCalibrationProgress.store(0.0f, std::memory_order_relaxed);
        triggerCalibrationState.store(static_cast<int>(TriggerCalibrationState::Idle), std::memory_order_release);
    }
    return true;
}

bool LfpLatencyProcessor::stopAcquisition()
{
    acquisitionActive.store(false, std::memory_order_release);
    sweepActive = false;
    fifoIndex = 0;
    currentSample = 0;
    publishedCurrentSample.store(0, std::memory_order_release);
    refractorySamplesRemaining = 0;
    numPendingTtlTriggers = 0;
    eventReceived.store(false, std::memory_order_release);
    std::fill(currentSweepSigned.begin(), currentSweepSigned.end(), 0.0f);
    currentSweepSignedTrackId.store(0, std::memory_order_release);

    const auto prevState = static_cast<TriggerCalibrationState>(triggerCalibrationState.load(std::memory_order_acquire));
    if (prevState == TriggerCalibrationState::SamplingNoise)
    {
        triggerCalibrationResetRequested.store(false, std::memory_order_release);
        triggerCalibrationProgress.store(0.0f, std::memory_order_relaxed);
        triggerCalibrationState.store(static_cast<int>(TriggerCalibrationState::Idle), std::memory_order_release);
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
                overlay.recentPoints.push_back({static_cast<int>(age),
                                                it->spikeSampleLatency,
                                                std::max(1, it->windowSize),
                                                it->threshold});
            }
        }

        overlays.push_back(std::move(overlay));
    }

    return overlays;
}

bool LfpLatencyProcessor::getSelectedUnitRecentHitPeaks(int maxHits, int &outGroupIndex, std::vector<float> &outPeaksUv)
{
    outGroupIndex = -1;
    outPeaksUv.clear();

    const std::lock_guard<std::mutex> lock(spikeGroups_mutex);
    for (size_t idx = 0; idx < spikeGroups.size(); ++idx)
    {
        const auto &sg = spikeGroups[idx];
        if (!sg.isActive)
        {
            continue;
        }

        outGroupIndex = static_cast<int>(idx);
        if (maxHits > 0 && !sg.spikeHistory.empty())
        {
            const size_t total = sg.spikeHistory.size();
            const size_t count = std::min(total, static_cast<size_t>(maxHits));
            outPeaksUv.reserve(count);
            for (size_t i = total - count; i < total; ++i)
            {
                const float peak = sg.spikeHistory[i].spikePeakValue;
                if (std::isfinite(peak) && peak >= 0.0f)
                {
                    outPeaksUv.push_back(peak);
                }
            }
        }
        return true;
    }

    return false;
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
                curSpikeGroup.pushWaveform(currentSweepSigned.data(), DATA_CACHE_SIZE_SAMPLES, newSpike.spikeSampleLatency, sweepSr, ct);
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

    const int refractorySamples = std::max(1, static_cast<int>(std::llround(dataSr * static_cast<double>(triggerRefractoryMs.load(std::memory_order_relaxed)) / 1000.0)));
    float stimThresh = stimulus_threshold.load(std::memory_order_relaxed);
    const float *bufPtr = buffer.getReadPointer(dataIdx);

    bool suppressAnalogTriggers = false;
    if (trigMode == static_cast<int>(TriggerSourceMode::AnalogThreshold) && bufPtr_pulses != nullptr)
    {
        const int trigNSamples = (trigStreamId == dataStreamId)
                                     ? dataNSamples
                                     : std::min(static_cast<int>(getNumSamplesInBlock(trigStreamId)), buffer.getNumSamples());
        double trigSr = dataSr;
        if (trigStreamId != dataStreamId && trigStream != nullptr)
        {
            const double rawTrigSr = static_cast<double>(trigStream->getSampleRate());
            trigSr = (std::isfinite(rawTrigSr) && rawTrigSr > 0.0) ? rawTrigSr : 30000.0;
        }

        const bool isSamplingNoise = (triggerCalibrationState.load(std::memory_order_acquire) == static_cast<int>(TriggerCalibrationState::SamplingNoise));
        if (isSamplingNoise)
        {
            suppressAnalogTriggers = true;
            if (triggerCalibrationResetRequested.exchange(false, std::memory_order_acq_rel))
            {
                calSampleCount = 0;
                calAbsMean = 0.0;
                calAbsM2 = 0.0;
                calNoisePeakAbs = 0.0;
            }

            const float durSec = triggerCalibrationDurationSec.load(std::memory_order_relaxed);
            const int64_t targetSamples = std::max<int64_t>(1, static_cast<int64_t>(std::llround(trigSr * static_cast<double>(durSec))));

            for (int m = 0; m < trigNSamples; ++m)
            {
                const float sample = bufPtr_pulses[m];
                if (!std::isfinite(sample))
                {
                    continue;
                }
                const double absVal = std::abs(static_cast<double>(sample));
                ++calSampleCount;
                const double delta = absVal - calAbsMean;
                calAbsMean += delta / static_cast<double>(calSampleCount);
                const double delta2 = absVal - calAbsMean;
                calAbsM2 += delta * delta2;
                if (absVal > calNoisePeakAbs)
                {
                    calNoisePeakAbs = absVal;
                }
            }

            const float progress = std::clamp(static_cast<float>(calSampleCount) / static_cast<float>(targetSamples), 0.0f, 1.0f);
            triggerCalibrationProgress.store(progress, std::memory_order_relaxed);

            if (calSampleCount >= targetSamples)
            {
                const double calAbsStd = (calSampleCount > 1)
                                             ? std::sqrt(std::max(0.0, calAbsM2 / static_cast<double>(calSampleCount - 1)))
                                             : 0.0;
                const double noiseBound = std::max(calNoisePeakAbs * 1.5, calAbsMean + 8.0 * calAbsStd);
                const float calibratedThresh = std::clamp(static_cast<float>(std::max(0.05, noiseBound)), 0.01f, 100000.0f);
                const float initialMax = computeNiceTriggerMax(std::max({calibratedThresh * 6.0f,
                                                                         static_cast<float>(calNoisePeakAbs) * 10.0f,
                                                                         5.0f}));

                stimThresh = calibratedThresh;
                stimulus_threshold.store(calibratedThresh, std::memory_order_relaxed);
                suggestedTriggerMax.store(initialMax, std::memory_order_relaxed);
                lastTriggerNoisePeakAbs.store(static_cast<float>(calNoisePeakAbs), std::memory_order_relaxed);
                lastTriggerNoiseStdAbs.store(static_cast<float>(calAbsStd), std::memory_order_relaxed);
                observedTriggerPeakAbs.store(static_cast<float>(calNoisePeakAbs), std::memory_order_relaxed);
                triggerCalibrationProgress.store(1.0f, std::memory_order_relaxed);
                triggerCalibrationState.store(static_cast<int>(TriggerCalibrationState::Completed), std::memory_order_release);
                triggerCalibrationRevision.fetch_add(1, std::memory_order_acq_rel);
                bumpStateRevision();
            }
        }
        else if (trigNSamples > 0)
        {
            float blockMaxAbs = -1.0f;
            for (int m = 0; m < trigNSamples; ++m)
            {
                const float sample = bufPtr_pulses[m];
                if (std::isfinite(sample))
                {
                    const float absVal = std::abs(sample);
                    if (absVal > blockMaxAbs)
                    {
                        blockMaxAbs = absVal;
                    }
                }
            }

            if (blockMaxAbs >= 0.0f)
            {
                const float prevPeak = observedTriggerPeakAbs.load(std::memory_order_relaxed);
                if (prevPeak < 0.0f || blockMaxAbs > prevPeak)
                {
                    observedTriggerPeakAbs.store(blockMaxAbs, std::memory_order_relaxed);
                }
                const float currentMax = suggestedTriggerMax.load(std::memory_order_relaxed);
                const float neededMax = blockMaxAbs * 1.25f;
                if (neededMax > currentMax)
                {
                    suggestedTriggerMax.store(computeNiceTriggerMax(neededMax), std::memory_order_relaxed);
                }
            }
        }
    }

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
    else if (!suppressAnalogTriggers && trigStreamId != dataStreamId)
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
            if (!suppressAnalogTriggers)
            {
                triggeredHere = (std::abs(bufPtr_pulses[n]) > stimThresh && refractorySamplesRemaining == 0);
            }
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
    settingsXml->setAttribute("triggerThresholdMax", static_cast<double>(getSuggestedTriggerMax()));
    settingsXml->setAttribute("autoCalibrateTriggerOnStart", getAutoCalibrateTriggerOnStart() ? 1 : 0);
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
        if (settingsXml->hasAttribute("triggerThresholdMax"))
        {
            setSuggestedTriggerMax(static_cast<float>(settingsXml->getDoubleAttribute("triggerThresholdMax", 150.0)));
        }
        if (settingsXml->hasAttribute("autoCalibrateTriggerOnStart"))
        {
            setAutoCalibrateTriggerOnStart(settingsXml->getIntAttribute("autoCalibrateTriggerOnStart", 1) != 0);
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
