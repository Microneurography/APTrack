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

#include "APSearchProcessor.h"
#include "APSearchEditor.h"
#include <algorithm>
#include <cmath>
#include <limits>

namespace
{
constexpr double kPi = 3.14159265358979323846;
} // namespace

void APSearchProcessor::Biquad::setHighPass(double sampleRate, double cutoffHz, double q)
{
    if (sampleRate <= 0.0 || cutoffHz <= 0.0 || cutoffHz >= sampleRate * 0.49)
    {
        b0 = 1.0; b1 = 0.0; b2 = 0.0; a1 = 0.0; a2 = 0.0;
        return;
    }
    const double w0 = 2.0 * kPi * cutoffHz / sampleRate;
    const double cosW0 = std::cos(w0);
    const double sinW0 = std::sin(w0);
    const double alpha = sinW0 / (2.0 * q);
    const double a0 = 1.0 + alpha;

    b0 = ((1.0 + cosW0) * 0.5) / a0;
    b1 = (-(1.0 + cosW0)) / a0;
    b2 = ((1.0 + cosW0) * 0.5) / a0;
    a1 = (-2.0 * cosW0) / a0;
    a2 = (1.0 - alpha) / a0;
}

void APSearchProcessor::Biquad::setLowPass(double sampleRate, double cutoffHz, double q)
{
    if (sampleRate <= 0.0 || cutoffHz <= 0.0 || cutoffHz >= sampleRate * 0.49)
    {
        b0 = 1.0; b1 = 0.0; b2 = 0.0; a1 = 0.0; a2 = 0.0;
        return;
    }
    const double w0 = 2.0 * kPi * cutoffHz / sampleRate;
    const double cosW0 = std::cos(w0);
    const double sinW0 = std::sin(w0);
    const double alpha = sinW0 / (2.0 * q);
    const double a0 = 1.0 + alpha;

    b0 = ((1.0 - cosW0) * 0.5) / a0;
    b1 = (1.0 - cosW0) / a0;
    b2 = ((1.0 - cosW0) * 0.5) / a0;
    a1 = (-2.0 * cosW0) / a0;
    a2 = (1.0 - alpha) / a0;
}

void APSearchProcessor::Biquad::setNotch(double sampleRate, double centerHz, double q)
{
    if (sampleRate <= 0.0 || centerHz <= 0.0 || centerHz >= sampleRate * 0.49)
    {
        b0 = 1.0; b1 = 0.0; b2 = 0.0; a1 = 0.0; a2 = 0.0;
        return;
    }
    const double w0 = 2.0 * kPi * centerHz / sampleRate;
    const double cosW0 = std::cos(w0);
    const double sinW0 = std::sin(w0);
    const double alpha = sinW0 / (2.0 * q);
    const double a0 = 1.0 + alpha;

    b0 = 1.0 / a0;
    b1 = (-2.0 * cosW0) / a0;
    b2 = 1.0 / a0;
    a1 = (-2.0 * cosW0) / a0;
    a2 = (1.0 - alpha) / a0;
}

APSearchProcessor::APSearchProcessor()
    : GenericProcessor("APTrack Search")
{
    setProcessorType(Processor::Type::SINK);
    configureFilters(30000.0);
}

APSearchProcessor::~APSearchProcessor() = default;

AudioProcessorEditor *APSearchProcessor::createEditor()
{
    editor = std::make_unique<APSearchEditor>(this);
    return editor.get();
}

void APSearchProcessor::configureFilters(double sr)
{
    if (!std::isfinite(sr) || sr <= 100.0)
    {
        sr = 30000.0;
    }
    configuredFilterSr = sr;
    samplesPerColumn = std::max(1, static_cast<int>(std::lround(sr / static_cast<double>(kColumnsPerSecond))));

    // 4th-order Butterworth bandpass (500 Hz - 3000 Hz)
    hpStage1.setHighPass(sr, 500.0, 0.541196100146197);
    hpStage2.setHighPass(sr, 500.0, 1.3065629648763766);
    lpStage1.setLowPass(sr, 3000.0, 0.541196100146197);
    lpStage2.setLowPass(sr, 3000.0, 1.3065629648763766);

    // 50 Hz mains + 3rd harmonic (150 Hz) notch filters
    notch50.setNotch(sr, 50.0, 10.0);
    notch150.setNotch(sr, 150.0, 12.0);

    // Out-of-band touch/mains/movement monitor (<200 Hz)
    artifactLp.setLowPass(sr, 200.0, 0.7071067811865476);

    hpStage1.reset();
    hpStage2.reset();
    lpStage1.reset();
    lpStage2.reset();
    notch50.reset();
    notch150.reset();
    artifactLp.reset();
}

void APSearchProcessor::resetAnalysisStateLocked()
{
    ringBuffer.fill(SearchEnvelopeColumn{});
    ringWriteIdx = 0;
    ringCount = 0;
    totalColumnsWritten = 0;
    histogram.fill(0.0f);
    sharedNoiseMadUv = 0.0f;
    sharedSpikePeakUv = 0.0f;
    sharedSpikeRateHz = 0.0f;
}

void APSearchProcessor::updateSettings()
{
    const int totalChannels = getTotalContinuousChannels();
    if (totalChannels > 0)
    {
        const int cur = dataChannelIdx.load(std::memory_order_relaxed);
        if (cur < 0 || cur >= totalChannels)
        {
            dataChannelIdx.store(0, std::memory_order_relaxed);
        }
        if (const ContinuousChannel *ch = getContinuousChannel(dataChannelIdx.load(std::memory_order_relaxed)))
        {
            if (const DataStream *stream = getDataStream(ch->getStreamId()))
            {
                const double sr = static_cast<double>(stream->getSampleRate());
                if (std::isfinite(sr) && sr > 100.0)
                {
                    activeSampleRate.store(sr, std::memory_order_relaxed);
                }
            }
        }
    }
    bumpStateRevision();
}

bool APSearchProcessor::startAcquisition()
{
    pendingClear.store(true, std::memory_order_relaxed);
    return true;
}

bool APSearchProcessor::stopAcquisition()
{
    return true;
}

void APSearchProcessor::setDataChannelIndex(int idx)
{
    const int total = getTotalContinuousChannels();
    if (total > 0)
    {
        idx = std::clamp(idx, 0, total - 1);
    }
    else
    {
        idx = std::max(0, idx);
    }
    dataChannelIdx.store(idx, std::memory_order_relaxed);
    pendingClear.store(true, std::memory_order_relaxed);
    bumpStateRevision();
}

void APSearchProcessor::setTimeSpanSec(int sec)
{
    sec = std::clamp(sec, 10, kMaxHistorySeconds);
    timeSpanSec.store(sec, std::memory_order_relaxed);
    bumpStateRevision();
}

void APSearchProcessor::setDetectionThresholdUv(float uv)
{
    uv = std::clamp(uv, 2.0f, 500.0f);
    detectionThresholdUv.store(uv, std::memory_order_relaxed);
    bumpStateRevision();
}

void APSearchProcessor::setArtifactCeilingUv(float uv)
{
    uv = std::clamp(uv, 25.0f, 1000.0f);
    artifactCeilingUv.store(uv, std::memory_order_relaxed);
    bumpStateRevision();
}

void APSearchProcessor::setDisplayRangeUv(float uv)
{
    uv = std::clamp(uv, 15.0f, 500.0f);
    displayRangeUv.store(uv, std::memory_order_relaxed);
    {
        std::lock_guard<std::mutex> lock(dataMutex);
        histogramRangeUv = uv;
        histogram.fill(0.0f);
    }
    bumpStateRevision();
}

void APSearchProcessor::setBandpassEnabled(bool enabled)
{
    bandpassEnabled.store(enabled, std::memory_order_relaxed);
    bumpStateRevision();
}

void APSearchProcessor::setNotch50HzEnabled(bool enabled)
{
    notch50HzEnabled.store(enabled, std::memory_order_relaxed);
    bumpStateRevision();
}

void APSearchProcessor::clearHistory()
{
    pendingClear.store(true, std::memory_order_relaxed);
    {
        std::lock_guard<std::mutex> lock(dataMutex);
        resetAnalysisStateLocked();
    }
    liveSnrRatio.store(0.0f, std::memory_order_relaxed);
    liveNoiseMadUv.store(0.0f, std::memory_order_relaxed);
    bumpStateRevision();
}

void APSearchProcessor::autoScaleDisplay()
{
    float noise = 0.0f;
    float peak = 0.0f;
    {
        std::lock_guard<std::mutex> lock(dataMutex);
        noise = sharedNoiseMadUv;
        peak = sharedSpikePeakUv;
    }

    if (noise <= 0.1f && peak <= 0.1f)
    {
        return;
    }

    const float targetRange = std::clamp(std::max(noise * 4.5f, peak * 1.45f), 25.0f, 400.0f);
    const float targetDet = std::clamp(noise * 2.4f, 5.0f, targetRange * 0.75f);
    setDisplayRangeUv(targetRange);
    setDetectionThresholdUv(targetDet);
}

void APSearchProcessor::logCurrentStatusToMessageCenter()
{
    const auto snap = getDisplaySnapshot();
    String msg = "APTrack Search | SNR: " + String(snap.snrRatio, 2) + "x ("
                 + String(snap.snrDb, 1) + " dB) | Noise(MAD): "
                 + String(snap.noiseMadUv, 1) + " uV | SpikePeak: "
                 + String(snap.spikePeakUv, 1) + " uV | Det: "
                 + String(snap.detectionThresholdUv, 1) + " uV";
    CoreServices::sendStatusMessage(msg);
}

void APSearchProcessor::process(AudioBuffer<float> &buffer)
{
    if (getNumDataStreams() == 0)
    {
        return;
    }

    const int numChannels = buffer.getNumChannels();
    const int chIdx = dataChannelIdx.load(std::memory_order_relaxed);
    if (numChannels <= 0 || chIdx < 0 || chIdx >= numChannels)
    {
        return;
    }

    const ContinuousChannel *dataChan = getContinuousChannel(chIdx);
    if (dataChan == nullptr)
    {
        return;
    }

    const uint16_t streamId = dataChan->getStreamId();
    const DataStream *stream = getDataStream(streamId);
    if (stream == nullptr)
    {
        return;
    }

    const int nSamples = std::min(static_cast<int>(getNumSamplesInBlock(streamId)), buffer.getNumSamples());
    if (nSamples <= 0)
    {
        return;
    }

    const double rawSr = static_cast<double>(stream->getSampleRate());
    const double sr = (std::isfinite(rawSr) && rawSr > 100.0) ? rawSr : 30000.0;
    activeSampleRate.store(sr, std::memory_order_relaxed);

    if (std::abs(sr - configuredFilterSr) > 1.0)
    {
        configureFilters(sr);
    }

    if (pendingClear.exchange(false, std::memory_order_relaxed))
    {
        hpStage1.reset();
        hpStage2.reset();
        lpStage1.reset();
        lpStage2.reset();
        notch50.reset();
        notch150.reset();
        artifactLp.reset();
        samplesInCurrentColumn = 0;
        colMinUv = 0.0f;
        colMaxUv = 0.0f;
        colSpikePosUv = 0.0f;
        colSpikeNegUv = 0.0f;
        colSpikeCount = 0;
        colHasSpike = false;
        colArtifact = false;
        colLowFreqSumSq = 0.0;
        colSpikeBandSumSq = 0.0;
        artifactBlankRemaining = 0;
        refractoryRemaining = 0;
        inCandidateSpike = false;
        candidateSamples = 0;
        candidatePeakPosUv = 0.0f;
        candidateMinNegUv = 0.0f;
        candidateSamplesAboveHalf = 0;
        localHistScratch.fill(0.0f);
        localHistSampleCount = 0;

        std::lock_guard<std::mutex> lock(dataMutex);
        resetAnalysisStateLocked();
    }

    const float *samples = buffer.getReadPointer(chIdx);
    const bool useBandpass = bandpassEnabled.load(std::memory_order_relaxed);
    const bool useNotch = notch50HzEnabled.load(std::memory_order_relaxed);
    const float detThresh = detectionThresholdUv.load(std::memory_order_relaxed);
    const float artCeiling = std::max(artifactCeilingUv.load(std::memory_order_relaxed), detThresh + 15.0f);
    const float curHistRange = std::max(15.0f, displayRangeUv.load(std::memory_order_relaxed));

    // Spike morphology timing constants in samples
    const int candidateWindowSamples = std::max(8, static_cast<int>(std::lround(sr * 0.0018))); // 1.8 ms
    const int minWidthSamples = std::max(2, static_cast<int>(std::lround(sr * 0.00012)));       // 0.12 ms
    const int maxWidthSamples = std::max(6, static_cast<int>(std::lround(sr * 0.0013)));        // 1.3 ms
    const int refractorySamples = std::max(10, static_cast<int>(std::lround(sr * 0.0015)));     // 1.5 ms
    const int blankSamples = std::max(30, static_cast<int>(std::lround(sr * 0.015)));           // 15 ms static-pop blanking
    const int peakBinStride = std::max(1, static_cast<int>(std::lround(sr * 0.002)));           // 2 ms sub-block for amplitude distribution

    float subBlockMaxAbs = 0.0f;
    float subBlockSigned = 0.0f;
    int subBlockCount = 0;

    for (int i = 0; i < nSamples; ++i)
    {
        const float raw = samples[i];
        if (!std::isfinite(raw))
        {
            continue;
        }

        // Out-of-band low-frequency touch/mains monitor (<200 Hz)
        const float lowFreq = artifactLp.processSample(raw);
        colLowFreqSumSq += static_cast<double>(lowFreq) * static_cast<double>(lowFreq);

        // Spike-band signal path
        float s = raw;
        if (useNotch)
        {
            s = notch50.processSample(s);
            s = notch150.processSample(s);
        }
        if (useBandpass)
        {
            s = hpStage1.processSample(s);
            s = hpStage2.processSample(s);
            s = lpStage1.processSample(s);
            s = lpStage2.processSample(s);
        }

        colSpikeBandSumSq += static_cast<double>(s) * static_cast<double>(s);

        const float absS = std::abs(s);

        // Hard artifact ceiling / static discharge pop detection
        if (absS >= artCeiling)
        {
            colArtifact = true;
            artifactBlankRemaining = blankSamples;
            inCandidateSpike = false;
        }

        if (artifactBlankRemaining > 0)
        {
            --artifactBlankRemaining;
        }
        else
        {
            // Track envelope bounds on clean signal
            if (samplesInCurrentColumn == 0)
            {
                colMinUv = s;
                colMaxUv = s;
            }
            else
            {
                if (s < colMinUv) colMinUv = s;
                if (s > colMaxUv) colMaxUv = s;
            }

            // Online robust noise floor (EMA of |s| on quiet sub-threshold samples)
            if (absS < detThresh)
            {
                emaAbsUv = emaAbsUv * 0.9992f + absS * 0.0008f;
            }

            // Sub-2ms peak-signed accumulator for amplitude distribution
            if (absS > subBlockMaxAbs)
            {
                subBlockMaxAbs = absS;
                subBlockSigned = s;
            }
            ++subBlockCount;
            if (subBlockCount >= peakBinStride)
            {
                const float norm = (subBlockSigned + curHistRange) / (2.0f * curHistRange);
                const int bin = std::clamp(static_cast<int>(norm * static_cast<float>(kHistogramBins)), 0, kHistogramBins - 1);
                localHistScratch[static_cast<size_t>(bin)] += 1.0f;
                ++localHistSampleCount;
                subBlockMaxAbs = 0.0f;
                subBlockSigned = 0.0f;
                subBlockCount = 0;
            }

            // Morphology-gated neuronal spike detector
            if (refractoryRemaining > 0)
            {
                --refractoryRemaining;
            }
            else if (!inCandidateSpike)
            {
                if (s >= detThresh)
                {
                    inCandidateSpike = true;
                    candidateSamples = 1;
                    candidatePeakPosUv = s;
                    candidateMinNegUv = s;
                    candidateSamplesAboveHalf = 1;
                }
            }
            else
            {
                ++candidateSamples;
                if (s > candidatePeakPosUv) candidatePeakPosUv = s;
                if (s < candidateMinNegUv) candidateMinNegUv = s;
                if (s >= detThresh * 0.5f)
                {
                    ++candidateSamplesAboveHalf;
                }

                if (candidateSamples >= candidateWindowSamples)
                {
                    // Validate brief axonal AP width (rejects slow movement waves & broad EMG)
                    const bool validWidth = (candidateSamplesAboveHalf >= minWidthSamples)
                                            && (candidateSamplesAboveHalf <= maxWidthSamples);
                    const bool validPeak = (candidatePeakPosUv >= detThresh)
                                           && (candidatePeakPosUv < artCeiling);

                    if (validWidth && validPeak)
                    {
                        colHasSpike = true;
                        ++colSpikeCount;
                        if (candidatePeakPosUv > colSpikePosUv)
                        {
                            colSpikePosUv = candidatePeakPosUv;
                        }
                        const float negMag = std::max(0.0f, -candidateMinNegUv);
                        if (negMag > colSpikeNegUv)
                        {
                            colSpikeNegUv = negMag;
                        }
                        if (emaSpikePeakUv <= 0.1f)
                        {
                            emaSpikePeakUv = candidatePeakPosUv;
                        }
                        else
                        {
                            emaSpikePeakUv = emaSpikePeakUv * 0.85f + candidatePeakPosUv * 0.15f;
                        }
                        // Give confirmed spikes extra histogram visibility in the red tail
                        const float norm = (candidatePeakPosUv + curHistRange) / (2.0f * curHistRange);
                        const int bin = std::clamp(static_cast<int>(norm * static_cast<float>(kHistogramBins)), 0, kHistogramBins - 1);
                        localHistScratch[static_cast<size_t>(bin)] += 2.5f;
                    }

                    inCandidateSpike = false;
                    refractoryRemaining = refractorySamples;
                }
            }
        }

        ++samplesInCurrentColumn;
        if (samplesInCurrentColumn >= samplesPerColumn)
        {
            const float invN = 1.0f / static_cast<float>(std::max(1, samplesInCurrentColumn));
            const float lowRms = std::sqrt(static_cast<float>(colLowFreqSumSq) * invN);
            const float spikeRms = std::sqrt(static_cast<float>(colSpikeBandSumSq) * invN);

            // Detect out-of-band touch / 50 Hz mains swell
            const bool lowFreqSurge = (lowRms > std::max(25.0f, emaLowFreqRmsUv * 2.2f))
                                      && (lowRms > spikeRms * 1.4f);
            if (lowFreqSurge)
            {
                colArtifact = true;
            }
            else
            {
                emaLowFreqRmsUv = emaLowFreqRmsUv * 0.96f + lowRms * 0.04f;
            }

            SearchEnvelopeColumn col{};
            col.minUv = colMinUv;
            col.maxUv = colMaxUv;
            col.spikePosUv = colSpikePosUv;
            col.spikeNegUv = colSpikeNegUv;
            col.spikeCount = colSpikeCount;
            col.hasSpike = colHasSpike;
            col.artifactFlag = colArtifact;
            col.lowFreqRmsUv = lowRms;
            col.spikeBandRmsUv = spikeRms;

            // Gentle decay of spike peak EMA when quiet so SNR reflects live signal
            if (!colHasSpike)
            {
                emaSpikePeakUv *= 0.992f;
            }

            // Convert quiet |x| EMA to Gaussian sigma estimate (E[|X|] = sigma * sqrt(2/pi) -> sigma ~= 1.2533 * E[|X|])
            const float noiseSigmaUv = std::max(0.5f, emaAbsUv * 1.253314f);
            const float snr = (emaSpikePeakUv > noiseSigmaUv) ? (emaSpikePeakUv / noiseSigmaUv) : 1.0f;

            liveNoiseMadUv.store(noiseSigmaUv, std::memory_order_relaxed);
            liveSnrRatio.store(snr, std::memory_order_relaxed);

            {
                std::lock_guard<std::mutex> lock(dataMutex);
                ringBuffer[static_cast<size_t>(ringWriteIdx)] = col;
                ringWriteIdx = (ringWriteIdx + 1) % kRingCapacity;
                if (ringCount < kRingCapacity)
                {
                    ++ringCount;
                }
                ++totalColumnsWritten;

                // Merge rolling histogram with ~4s half-life decay
                constexpr float kHistDecay = 0.988f;
                for (size_t b = 0; b < kHistogramBins; ++b)
                {
                    histogram[b] = histogram[b] * kHistDecay + localHistScratch[b];
                }
                histogramRangeUv = curHistRange;
                sharedNoiseMadUv = noiseSigmaUv;
                sharedSpikePeakUv = emaSpikePeakUv;

                // Estimate recent 2-second spike rate
                const int rateWindowCols = std::min(ringCount, kColumnsPerSecond * 2);
                int recentSpikes = 0;
                for (int k = 0; k < rateWindowCols; ++k)
                {
                    const int idx = (ringWriteIdx - 1 - k + kRingCapacity) % kRingCapacity;
                    recentSpikes += ringBuffer[static_cast<size_t>(idx)].spikeCount;
                }
                sharedSpikeRateHz = (rateWindowCols > 0)
                                        ? (static_cast<float>(recentSpikes) * static_cast<float>(kColumnsPerSecond) / static_cast<float>(rateWindowCols))
                                        : 0.0f;
            }

            // Reset column accumulators
            samplesInCurrentColumn = 0;
            colMinUv = 0.0f;
            colMaxUv = 0.0f;
            colSpikePosUv = 0.0f;
            colSpikeNegUv = 0.0f;
            colSpikeCount = 0;
            colHasSpike = false;
            colArtifact = false;
            colLowFreqSumSq = 0.0;
            colSpikeBandSumSq = 0.0;
            localHistScratch.fill(0.0f);
            localHistSampleCount = 0;
        }
    }
}

SearchDisplaySnapshot APSearchProcessor::getDisplaySnapshot() const
{
    SearchDisplaySnapshot snap;
    snap.detectionThresholdUv = detectionThresholdUv.load(std::memory_order_relaxed);
    snap.artifactCeilingUv = artifactCeilingUv.load(std::memory_order_relaxed);
    snap.displayRangeUv = displayRangeUv.load(std::memory_order_relaxed);
    snap.timeSpanSec = timeSpanSec.load(std::memory_order_relaxed);
    snap.sampleRate = activeSampleRate.load(std::memory_order_relaxed);
    snap.columnsPerSecond = kColumnsPerSecond;

    const int desiredCols = std::clamp(snap.timeSpanSec * kColumnsPerSecond, 1, kRingCapacity);

    std::lock_guard<std::mutex> lock(dataMutex);
    snap.histRangeUv = histogramRangeUv;
    snap.noiseMadUv = sharedNoiseMadUv;
    snap.spikePeakUv = sharedSpikePeakUv;
    snap.spikeRateHz = sharedSpikeRateHz;
    snap.totalColumnsWritten = totalColumnsWritten;

    if (snap.noiseMadUv > 0.1f && snap.spikePeakUv > snap.noiseMadUv)
    {
        snap.snrRatio = snap.spikePeakUv / snap.noiseMadUv;
        snap.snrDb = 20.0f * std::log10(snap.snrRatio);
    }
    else
    {
        snap.snrRatio = (snap.noiseMadUv > 0.1f) ? 1.0f : 0.0f;
        snap.snrDb = 0.0f;
    }

    snap.histCounts.assign(histogram.begin(), histogram.end());

    const int available = std::min(ringCount, desiredCols);
    snap.columns.resize(static_cast<size_t>(available));
    const int startIdx = (ringWriteIdx - available + kRingCapacity) % kRingCapacity;
    for (int i = 0; i < available; ++i)
    {
        const int idx = (startIdx + i) % kRingCapacity;
        snap.columns[static_cast<size_t>(i)] = ringBuffer[static_cast<size_t>(idx)];
    }

    return snap;
}

void APSearchProcessor::saveCustomParametersToXml(XmlElement *parentElement)
{
    if (parentElement == nullptr)
    {
        return;
    }
    XmlElement *params = parentElement->createNewChildElement("APSEARCH_PARAMS");
    params->setAttribute("dataChannelIdx", getDataChannelIndex());
    params->setAttribute("timeSpanSec", getTimeSpanSec());
    params->setAttribute("detectionThresholdUv", static_cast<double>(getDetectionThresholdUv()));
    params->setAttribute("artifactCeilingUv", static_cast<double>(getArtifactCeilingUv()));
    params->setAttribute("displayRangeUv", static_cast<double>(getDisplayRangeUv()));
    params->setAttribute("bandpassEnabled", isBandpassEnabled());
    params->setAttribute("notch50HzEnabled", isNotch50HzEnabled());
}

void APSearchProcessor::loadCustomParametersFromXml(XmlElement *customParamsXml)
{
    if (customParamsXml == nullptr)
    {
        return;
    }
    XmlElement *params = customParamsXml->getChildByName("APSEARCH_PARAMS");
    if (params == nullptr)
    {
        return;
    }

    setDataChannelIndex(params->getIntAttribute("dataChannelIdx", 0));
    setTimeSpanSec(params->getIntAttribute("timeSpanSec", 120));
    setDetectionThresholdUv(static_cast<float>(params->getDoubleAttribute("detectionThresholdUv", 32.0)));
    setArtifactCeilingUv(static_cast<float>(params->getDoubleAttribute("artifactCeilingUv", 150.0)));
    setDisplayRangeUv(static_cast<float>(params->getDoubleAttribute("displayRangeUv", 65.0)));
    setBandpassEnabled(params->getBoolAttribute("bandpassEnabled", true));
    setNotch50HzEnabled(params->getBoolAttribute("notch50HzEnabled", true));
}
