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

#ifndef APSEARCHPROCESSOR_H_INCLUDED
#define APSEARCHPROCESSOR_H_INCLUDED

#include <ProcessorHeaders.h>
#include <array>
#include <atomic>
#include <cstdint>
#include <mutex>
#include <vector>

struct SearchEnvelopeColumn
{
    float minUv = 0.0f;
    float maxUv = 0.0f;
    float spikePosUv = 0.0f;
    float spikeNegUv = 0.0f;
    int spikeCount = 0;
    bool hasSpike = false;
    bool artifactFlag = false;
    float lowFreqRmsUv = 0.0f;
    float spikeBandRmsUv = 0.0f;
};

struct SearchDisplaySnapshot
{
    std::vector<SearchEnvelopeColumn> columns; // oldest -> newest
    std::vector<float> histCounts;             // aligned with [-histRangeUv, +histRangeUv]
    float histRangeUv = 80.0f;
    float noiseMadUv = 0.0f;
    float spikePeakUv = 0.0f;
    float snrRatio = 0.0f;
    float snrDb = 0.0f;
    float spikeRateHz = 0.0f;
    float detectionThresholdUv = 32.0f;
    float artifactCeilingUv = 150.0f;
    float displayRangeUv = 65.0f;
    int timeSpanSec = 120;
    double sampleRate = 30000.0;
    int columnsPerSecond = 20;
    uint64_t totalColumnsWritten = 0;
};

/**
    Standalone Open Ephys SINK processor ("APTrack Search") for pre-isolation
    microneurography foot-brushing and electrode SNR optimization.

    Maintains a long-duration (up to 5 minutes) min-max noise envelope,
    morphology-gated spike detections, out-of-band touch/artifact flagging,
    and a live amplitude distribution aligned with the trace Y-axis.
*/
class APSearchProcessor : public GenericProcessor
{
public:
    static constexpr int kColumnsPerSecond = 20;         // 50 ms per envelope column
    static constexpr int kMaxHistorySeconds = 300;       // 5 minutes max rolling history
    static constexpr int kRingCapacity = kColumnsPerSecond * kMaxHistorySeconds; // 6000 columns
    static constexpr int kHistogramBins = 64;

    APSearchProcessor();
    ~APSearchProcessor() override;

    bool hasEditor() const { return true; }
    AudioProcessorEditor *createEditor() override;

    void process(AudioBuffer<float> &buffer) override;
    void updateSettings() override;
    bool startAcquisition() override;
    bool stopAcquisition() override;

    void saveCustomParametersToXml(XmlElement *parentElement) override;
    void loadCustomParametersFromXml(XmlElement *customParamsXml) override;

    // Thread-safe controls (called from UI thread)
    void setDataChannelIndex(int idx);
    int getDataChannelIndex() const { return dataChannelIdx.load(std::memory_order_relaxed); }

    void setTimeSpanSec(int sec);
    int getTimeSpanSec() const { return timeSpanSec.load(std::memory_order_relaxed); }

    void setDetectionThresholdUv(float uv);
    float getDetectionThresholdUv() const { return detectionThresholdUv.load(std::memory_order_relaxed); }

    void setArtifactCeilingUv(float uv);
    float getArtifactCeilingUv() const { return artifactCeilingUv.load(std::memory_order_relaxed); }

    void setDisplayRangeUv(float uv);
    float getDisplayRangeUv() const { return displayRangeUv.load(std::memory_order_relaxed); }

    void setBandpassEnabled(bool enabled);
    bool isBandpassEnabled() const { return bandpassEnabled.load(std::memory_order_relaxed); }

    void setNotch50HzEnabled(bool enabled);
    bool isNotch50HzEnabled() const { return notch50HzEnabled.load(std::memory_order_relaxed); }

    void clearHistory();
    void autoScaleDisplay();
    void logCurrentStatusToMessageCenter();

    // Thread-safe snapshot for the visualizer (20 Hz UI timer)
    SearchDisplaySnapshot getDisplaySnapshot() const;

    // Lightweight live readouts for the compact signal-chain editor
    float getLiveSnrRatio() const { return liveSnrRatio.load(std::memory_order_relaxed); }
    float getLiveNoiseMadUv() const { return liveNoiseMadUv.load(std::memory_order_relaxed); }
    uint64_t getStateRevision() const { return stateRevision.load(std::memory_order_relaxed); }
    void bumpStateRevision() { stateRevision.fetch_add(1, std::memory_order_relaxed); }

private:
    struct Biquad
    {
        double b0 = 1.0, b1 = 0.0, b2 = 0.0;
        double a1 = 0.0, a2 = 0.0;
        double z1 = 0.0, z2 = 0.0;

        void reset()
        {
            z1 = 0.0;
            z2 = 0.0;
        }

        inline float processSample(float x)
        {
            const double in = static_cast<double>(x);
            const double out = b0 * in + z1;
            z1 = b1 * in - a1 * out + z2;
            z2 = b2 * in - a2 * out;
            return static_cast<float>(out);
        }

        void setHighPass(double sampleRate, double cutoffHz, double q = 0.7071067811865476);
        void setLowPass(double sampleRate, double cutoffHz, double q = 0.7071067811865476);
        void setNotch(double sampleRate, double centerHz, double q = 10.0);
    };

    void configureFilters(double sr);
    void resetAnalysisStateLocked();

    // Atomic parameters
    std::atomic<int> dataChannelIdx{0};
    std::atomic<int> timeSpanSec{120};
    std::atomic<float> detectionThresholdUv{32.0f};
    std::atomic<float> artifactCeilingUv{150.0f};
    std::atomic<float> displayRangeUv{65.0f};
    std::atomic<bool> bandpassEnabled{true};
    std::atomic<bool> notch50HzEnabled{true};
    std::atomic<double> activeSampleRate{30000.0};
    std::atomic<float> liveSnrRatio{0.0f};
    std::atomic<float> liveNoiseMadUv{0.0f};
    std::atomic<uint64_t> stateRevision{1};
    std::atomic<bool> pendingClear{false};

    // Audio-thread filter bank (owned & accessed only by process() / configureFilters())
    double configuredFilterSr = 0.0;
    Biquad hpStage1;
    Biquad hpStage2;
    Biquad lpStage1;
    Biquad lpStage2;
    Biquad notch50;
    Biquad notch150;
    Biquad artifactLp; // <200 Hz out-of-band touch/mains monitor

    // Audio-thread column accumulator
    int samplesInCurrentColumn = 0;
    int samplesPerColumn = 1500; // updated from sampleRate / kColumnsPerSecond
    float colMinUv = 0.0f;
    float colMaxUv = 0.0f;
    float colSpikePosUv = 0.0f;
    float colSpikeNegUv = 0.0f;
    int colSpikeCount = 0;
    bool colHasSpike = false;
    bool colArtifact = false;
    double colLowFreqSumSq = 0.0;
    double colSpikeBandSumSq = 0.0;

    // Spike morphology & artifact blanking state (audio thread)
    int artifactBlankRemaining = 0;
    int refractoryRemaining = 0;
    bool inCandidateSpike = false;
    int candidateSamples = 0;
    float candidatePeakPosUv = 0.0f;
    float candidateMinNegUv = 0.0f;
    int candidateSamplesAboveHalf = 0;

    // Online robust noise estimator (running baseline on |filtered| samples)
    float emaAbsUv = 10.0f;
    float emaLowFreqRmsUv = 12.0f;
    float emaSpikePeakUv = 0.0f;

    // Shared ring buffer & histogram (guarded by dataMutex, brief lock only once per 50 ms column)
    mutable std::mutex dataMutex;
    std::array<SearchEnvelopeColumn, kRingCapacity> ringBuffer{};
    int ringWriteIdx = 0;
    int ringCount = 0;
    uint64_t totalColumnsWritten = 0;

    std::array<float, kHistogramBins> histogram{};
    float histogramRangeUv = 80.0f;
    float sharedNoiseMadUv = 0.0f;
    float sharedSpikePeakUv = 0.0f;
    float sharedSpikeRateHz = 0.0f;

    // Local scratch histogram accumulated over 50 ms before merging under lock
    std::array<float, kHistogramBins> localHistScratch{};
    int localHistSampleCount = 0;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR(APSearchProcessor)
};

#endif // APSEARCHPROCESSOR_H_INCLUDED
