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

#ifndef LFPLATENCYPROCESSOR_H_INCLUDED
#define LFPLATENCYPROCESSOR_H_INCLUDED
#include <ProcessorHeaders.h>
#ifdef _WIN32

#define NOGDI
#define NOMINMAX

#include <Windows.h>
#endif
#include <algorithm>
#include <array>
#include <atomic>
#include <cmath>
#include <cstdint>
#include <functional>
#include <limits>
#include <map>
#include <memory>
#include <mutex>
#include <queue>
#include <string>
#include <unordered_map>
#include <vector>
#include "pulsePalController/ppController.h"

// fifo buffer size. height in pixels of spectrogram image
#define FIFO_BUFFER_SIZE 30000

// Width in pixels of spectrogram image
// 300 pixels = 300 tracks approx 5 min
#define SPECTROGRAM_WIDTH 300

#define SPECTROGRAM_HEIGHT 300

#define PPCONTROLLER_WIDTH 305

#define PPCONTROLLER_HEIGHT 144

#define EVENT_DETECTION_THRESHOLD 1500

#define DATA_CACHE_SIZE_SAMPLES 30000

#define DATA_CACHE_SIZE_TRACKS 300

// for debug
#define SEARCH_BOX_WIDTH 3

class ppController;
struct SpikeInfo
{
    int64_t spikeSampleNumber = 0;   // exact recording sample number of the spike on dataStream
    int64_t triggerSampleNumber = 0; // exact recording sample number of the stimulus trigger
    double spikeTimestamp = -1.0;    // Open Ephys timestamp in seconds of the spike
    double triggerTimestamp = -1.0;  // Open Ephys timestamp in seconds of the trigger
    double sampleRate = 30000.0;     // sample rate (Hz) of dataStream for this sweep
    uint16_t streamId = 0;           // Open Ephys DataStream ID of the data channel
    int spikeSampleLatency = 0;      // the spike time relative to the stimulus (samples)
    float spikePeakValue = 0.0f;     // the peak value (uV)
    int windowSize = 30;             // half window size (samples) used to identify spike
    float threshold = 0.0f;          // the threshold value (uV) used to detect
    float stimulusVoltage = 0.0f;    // the stimulus voltage used to elicit the spike
    int trackIndex = 0;              // the track index for the stimulus (currentTrack)
};

enum class TriggerSourceMode : int
{
    AnalogThreshold = 0,
    DigitalTTL = 1
};

enum class TriggerCalibrationState : int
{
    Idle = 0,
    Armed = 1,
    SamplingNoise = 2,
    Completed = 3
};

struct TriggerCalibrationSnapshot
{
    TriggerCalibrationState state = TriggerCalibrationState::Idle;
    float progress = 0.0f;
    float calibratedThreshold = 2.5f;
    float suggestedMax = 150.0f;
    float noisePeakAbs = -1.0f;
    float noiseStdAbs = 0.0f;
    float observedPeakAbs = -1.0f;
    bool autoCalibrateOnStart = true;
    uint64_t calibrationRevision = 0;
};

struct PersistentUiState
{
    float lowImageThreshold = 5.0f;
    float highImageThreshold = 80.0f;
    float detectionThreshold = 20.0f;
    bool extendedColorScale = false;
    int colorStyle = 1;
    int searchBoxLocation = 150;
    int searchBoxWidth = 100;
    int subsamplesPerWindow = 60;
    int startingSample = 0;
    float stimulusVoltage = 0.0f;
    float stimulusVoltageMin = 0.5f;
    float stimulusVoltageMax = 10.0f;
    int stimuli = 4;
};

enum class AuxColorMapId : int
{
    Viridis = 0,
    Inferno = 1,
    CoolWarm = 2,
    Gray = 3
};

struct AuxChannelConfig
{
    int channelIndex = 0;
    juce::String label;
    bool visible = true;
    float minValue = 0.0f;
    float maxValue = 5.0f;
    float offset = 0.0f;          // subtracted from raw sample before multiplying
    float scale = 1.0f;           // multiplier applied after subtracting offset: (raw - offset) * scale
    juce::String units;           // optional display units (e.g. "C", "mA", "V")
    int colorMapId = static_cast<int>(AuxColorMapId::Viridis);
};

struct AuxChannelRowSnapshot
{
    int index = 0;
    AuxChannelConfig config{};
    juce::String resolvedName;
    std::vector<float> values; // indexed by trackAge (0 = latest / "Now"), NaN if unavailable
    float latestValue = std::numeric_limits<float>::quiet_NaN();
};

struct WaveformSnapshot
{
    bool isUnitAligned = false; // true = per-unit peak-aligned ring; false = live search ROI
    int groupIndex = -1;
    std::vector<float> latestSamples;
    std::vector<float> averageSamples;
    std::vector<std::vector<float>> recentTraces;
    int windowStartSample = 0; // relative to trigger (ROI mode) or -preSamples (unit mode)
    int roiStartOffset = 0;
    int roiEndOffset = 0;
    int centerOffset = 0;      // peak index (preSamples) in unit mode, or ROI center
    int avgSweepCount = 0;     // hit count in unit ring (or 1 in live ROI mode)
    float latestSignedPeak = 0.0f;
    int latestPeakOffset = -1;
    uint32_t currentTrack = 0;
    double sampleRate = 30000.0;
};

class SpikeGroup
{
public:
    struct RecentTrial
    {
        bool detected = false;
        float stimulusVoltage = 0.0f;
    };

    static constexpr size_t kRecentHistoryWindow = 10;
    static constexpr int kUnitWaveformRingSize = 20;
    static constexpr int kUnitWaveformPreSamples = 45;
    static constexpr int kUnitWaveformPostSamples = 75;
    static constexpr int kUnitWaveformLength = kUnitWaveformPreSamples + kUnitWaveformPostSamples;

    SpikeGroup() : spikeHistory(), recentHistory(), templateSpike(), isTracking(false), isActive(false)
    {
        spikeHistory.reserve(1000);
    };

    void pushWaveform(const float *sweepSigned, int sweepLen, int peakSampleLatency, double sr, uint32_t trackId)
    {
        auto &dst = waveformRing[static_cast<size_t>(waveformRingHead)];
        if (sweepSigned != nullptr && sweepLen > 0)
        {
            for (int i = 0; i < kUnitWaveformLength; ++i)
            {
                const int srcIdx = peakSampleLatency - kUnitWaveformPreSamples + i;
                dst[static_cast<size_t>(i)] = (srcIdx >= 0 && srcIdx < sweepLen) ? sweepSigned[srcIdx] : 0.0f;
            }
            lastWaveformSignedPeak = (peakSampleLatency >= 0 && peakSampleLatency < sweepLen) ? sweepSigned[peakSampleLatency] : 0.0f;
        }
        else
        {
            dst.fill(0.0f);
            lastWaveformSignedPeak = 0.0f;
        }
        lastWaveformSampleRate = (sr > 0.0) ? sr : 30000.0;
        lastWaveformTrack = trackId;
        waveformRingHead = (waveformRingHead + 1) % kUnitWaveformRingSize;
        waveformRingCount = std::min(waveformRingCount + 1, kUnitWaveformRingSize);
    }

    void clearWaveforms()
    {
        waveformRingHead = 0;
        waveformRingCount = 0;
        lastWaveformSignedPeak = 0.0f;
        lastWaveformTrack = 0;
    }

    std::vector<SpikeInfo> spikeHistory;
    std::deque<RecentTrial> recentHistory;
    SpikeInfo templateSpike;            // the information used to determine the spike
    bool isTracking;                    // is the stimulus volt being tracked?
    bool isActive;                      // is this spike currently active
    float stimulusVoltage50pct = -1.0f; // the last known 50pct firing voltage
    uint32_t lastEvaluatedTrack = 0;

    std::array<std::array<float, kUnitWaveformLength>, kUnitWaveformRingSize> waveformRing{};
    int waveformRingHead = 0;
    int waveformRingCount = 0;
    double lastWaveformSampleRate = 30000.0;
    float lastWaveformSignedPeak = 0.0f;
    uint32_t lastWaveformTrack = 0;
};

struct SpikeGroupSnapshot
{
    SpikeInfo templateSpike{};
    bool isTracking = false;
    bool isActive = false;
    float stimulusVoltage50pct = -1.0f;
    int recentHits = 0;
    int recentTrials = 0;
};

struct SpikeTrajectoryPoint
{
    int trackAge = 0; // 0 = currentTrack, 1 = previous, etc.
    int sampleLatency = 0;
    int windowSize = 1;
    float threshold = 0.0f;
};

struct SpikeGroupOverlay
{
    int groupIndex = 0;
    SpikeInfo templateSpike{};
    bool isActive = false;
    bool isTracking = false;
    bool hasLastTrial = false;
    bool lastTrialHit = false;
    std::vector<SpikeTrajectoryPoint> recentPoints;
};

struct SpikeExportRow
{
    int groupIndex = 0;
    SpikeInfo info{};
};

class LfpLatencyProcessor : public GenericProcessor

{
public:
    /** The class constructor, used to initialize any members. */
    LfpLatencyProcessor();

    /** The class destructor, used to deallocate memory */
    ~LfpLatencyProcessor();

    /** If the processor has a custom editor, this method must be defined to instantiate it. */
    AudioProcessorEditor *createEditor() override;

    /** Defines the functionality of the processor.
        The process method is called every time a new data buffer is available.
    */
    void process(AudioSampleBuffer &buffer) override;

    /** The method that standard controls on the editor will call.
        It is recommended that any variables used by the "process" function
        are modified only through this method while data acquisition is active. */
    void setParameter(int parameterIndex, float newValue) override;

    /** This method is a critical section, protected a mutex lock. Allows you to save slider values, and maybe
    some data if you wanted in a file called LastLfpLatencyPluginComponents */
    static void saveRecoveryData(std::unordered_map<std::string, juce::String> *valuesMap);

    /** Starts by asking the user if they would like to load data from LastLfpLatencyPluginComponents,
    the rest is a critical section protected by the same mutex lock as saveRecoveryData. */
    static void loadRecoveryData(std::unordered_map<std::string, juce::String> *valuesMap);

    /** Saving custom settings to XML. */
    void saveCustomParametersToXml(XmlElement *parentElement) override;

    /** Load custom settings from XML*/
    void loadCustomParametersFromXml(XmlElement *customParamsXml) override;

    void handleTTLEvent(TTLEventPtr event) override;

    virtual void createEventChannels();

    /** Optional method called every time the signal chain is refreshed or changed in any way. */
    void updateSettings() override;

    bool startAcquisition() override;
    bool stopAcquisition() override;
    double getActiveDataSampleRate() const;

    int getTriggerSourceMode() const;
    void setTriggerSourceMode(int mode);
    int getTriggerTtlLine() const;
    void setTriggerTtlLine(int line);
    float getTriggerRefractoryMs() const;
    void setTriggerRefractoryMs(float ms);
    float getArtifactBlankingMs() const;
    void setArtifactBlankingMs(float ms);
    float getTriggerThreshold() const;
    void setTriggerThreshold(float v);
    float getSuggestedTriggerMax() const;
    void setSuggestedTriggerMax(float maxVal);
    bool getAutoCalibrateTriggerOnStart() const;
    void setAutoCalibrateTriggerOnStart(bool enabled);
    void startTriggerNoiseCalibration(float durationSec = 2.0f);
    void cancelTriggerNoiseCalibration();
    TriggerCalibrationSnapshot getTriggerCalibrationSnapshot() const;
    int getDataChannelIndex() const;
    void setDataChannelIndex(int idx);
    int getTriggerChannelIndex() const;
    void setTriggerChannelIndex(int idx);

    PersistentUiState getPersistentUiState() const;
    void setPersistentUiState(const PersistentUiState &state);
    uint64_t getStateRevision() const;
    void bumpStateRevision();

    static constexpr int kMaxAuxChannels = 8;
    bool getShowAuxChannelBar() const;
    void setShowAuxChannelBar(bool show);
    std::vector<AuxChannelConfig> getAuxChannelConfigs() const;
    int getAuxChannelCount() const;
    int addAuxChannel(const AuxChannelConfig &cfg);
    void removeAuxChannel(int index);
    void updateAuxChannel(int index, const AuxChannelConfig &cfg);
    bool computeAuxChannelAutoScale(int index, int maxTrackAge, float &outMin, float &outMax) const;
    std::vector<AuxChannelRowSnapshot> getAuxChannelSnapshots(int maxTrackAge, bool onlyVisible = true) const;
    juce::String getContinuousChannelDisplayName(int channelIndex) const;

    bool getUnitWaveformSnapshot(int groupIndex, WaveformSnapshot &out) const;
    bool getLiveRoiWaveformSnapshot(int centerSample, int halfWindow, WaveformSnapshot &out) const;
    void resetUnitWaveformRing(int groupIndex);

    /** Method to allow the visualizer to check eventDetection flag*/
    bool checkEventReceived();

    /** Method to allow the visualizer to reset the eventDetection flag*/
    void resetEventFlag();

    /**
     Returns pointer to first element of latency track data of last (second most current) track. Equivalent to getdataCacheRow(0)
     */
    float *getdataCacheLastRow();

    /**
     Returns pointer to first element of raw circular array.
     */
    float *getdataCache();

    // Sets data channel back to default
    void resetDataChannel();

    // Sets trigger channel to default
    void resetTriggerChannel();

    /**
     Returns pointer to stored latency track data, one track at a time (0 being current/latest track).
     Returns nullptr if track index is out of range.
     */
    float *getdataCacheRow(int track);

    void changeParameter(int parameterID, float value);

    int getParameterInt(int parameterID);

    int getSamplesPerSubsampleWindow();

    void pushLatencyData(int latency);

    int getLatencyData(int track);

    int fifoIndex = 0;

    std::atomic<uint32_t> currentTrack{0};
    int currentSample = 0;

    // debug
    float getParameterFloat(int parameterID);

    // Functions used to save data
    void addMessage(std::string message);

    void addSpike(std::string spike);

    void addSpikeGroup(SpikeInfo templateSpike, bool isSelected = false);
    void removeSpikeGroup(int i);

    bool getSpikeGroupSnapshot(int i, SpikeGroupSnapshot &out);
    int getSpikeGroupCount();
    uint32_t getCurrentTrack() const;
    int getPublishedCurrentSample() const;
    std::vector<SpikeGroupOverlay> getSpikeGroupOverlays(int maxTrackAge);
    bool getSelectedUnitRecentHitPeaks(int maxHits, int &outGroupIndex, std::vector<float> &outPeaksUv);
    float getPeakInWindow(int trackAge, int centerSample, int halfWindow);
    std::vector<SpikeExportRow> getAllSpikeHistoryForExport();
    int getSelectedSpike();
    void setSelectedSpike(int i);
    void setSelectedSpikeLocation(int loc);
    void setSelectedSpikeThreshold(float val);
    void setSelectedSpikeWindow(int window);

    int getTrackingSpike();
    void setTrackingSpike(int i);

    float getStimulusVoltage();
    void setStimulusVoltage(float sv);

    float getTrackingIncreaseRate();
    void setTrackingIncreaseRate(float sv);

    float getTrackingDecreaseRate();
    void setTrackingDecreaseRate(float sv);

    std::unique_ptr<ppController> pulsePalController;

private:
    friend class ppController;
    float stimulusVoltage = 0.0f;

    std::atomic<int> publishedCurrentSample{0};

    std::atomic<float> trackingIncreaseRate{0.01f};
    std::atomic<float> trackingDecreaseRate{0.01f};
    // debug
    float lastReceivedDACPulse = 0.0f;

    std::atomic<int> dataChannel_idx{0};
    std::atomic<int> triggerChannel_idx{0};

    int triggerChannel_threshold = 0;

    std::atomic<double> activeDataSampleRate{30000.0};

    void trackSpikes(uint32_t ct, uint16_t dataStreamId, int64_t dataBlockStartSample, double dataBlockStartTs, double dataSr, bool forceLock); // updates the currently tracked spike group
    void emitUnitTextEvent(const std::string &jsonMsg, int64_t spikeSampleNumber, int64_t dataBlockStartSample, double dataSr);
    void trackThreshold();

    std::vector<SpikeGroup> spikeGroups; // The groups of spikes that have been traced
    mutable std::mutex spikeGroups_mutex;

    std::vector<float> dataCache;
    std::vector<float> currentSweepSigned;
    std::atomic<uint32_t> currentSweepSignedTrackId{0};
    std::vector<int64_t> dataCacheTimestamps;
    std::vector<double> dataCacheTriggerTimestampsSec;
    std::vector<double> dataCacheSampleRates;
    std::vector<uint16_t> dataCacheStreamIds;
    bool sweepActive = false;
    int spikeLocation[DATA_CACHE_SIZE_TRACKS] = {};

    std::atomic<bool> eventReceived{false};
    int refractorySamplesRemaining = 0;

    std::atomic<int> triggerSourceMode{0};
    std::atomic<int> triggerTtlLine{0};
    std::atomic<float> triggerRefractoryMs{200.0f};
    std::atomic<float> artifactBlankingMs{5.0f};

    std::array<int, 32> pendingTtlTriggerSamples{};
    size_t numPendingTtlTriggers = 0;
    uint16_t activeProcessDataStreamId = 0;
    int64_t activeProcessDataBlockStartSample = 0;
    double activeProcessDataBlockStartTs = -1.0;
    double activeProcessDataSr = 30000.0;
    int activeProcessDataNSamples = 0;

    EventChannel *pulsePalEventPtr = nullptr;
    EventChannel *spikeEventPtr = nullptr;
    std::unordered_map<uint16_t, SpikeChannel *> streamSpikeChannels;

    std::atomic<int> samplesPerSubsampleWindow{60};
    std::atomic<int> samplesAfterStimulusStart{0};

    int peakThreshold = 0;

    std::atomic<float> stimulus_threshold{2.5f};
    std::atomic<float> suggestedTriggerMax{150.0f};
    std::atomic<bool> acquisitionActive{false};
    std::atomic<bool> autoCalibrateTriggerOnStart{true};
    std::atomic<int> triggerCalibrationState{static_cast<int>(TriggerCalibrationState::Idle)};
    std::atomic<bool> triggerCalibrationResetRequested{false};
    std::atomic<float> triggerCalibrationDurationSec{2.0f};
    std::atomic<float> triggerCalibrationProgress{0.0f};
    std::atomic<float> lastTriggerNoisePeakAbs{-1.0f};
    std::atomic<float> lastTriggerNoiseStdAbs{0.0f};
    std::atomic<float> observedTriggerPeakAbs{-1.0f};
    std::atomic<uint64_t> triggerCalibrationRevision{0};

    // Audio-thread-only Welford accumulators for noise calibration
    int64_t calSampleCount = 0;
    double calAbsMean = 0.0;
    double calAbsM2 = 0.0;
    double calNoisePeakAbs = 0.0;

    static float computeNiceTriggerMax(float rawMax);

    mutable std::mutex persistentState_mutex;
    PersistentUiState persistentUiState;
    std::atomic<uint64_t> stateRevision{0};

    struct AuxChannelEntry
    {
        AuxChannelConfig config{};
        int storageSlot = -1;
    };

    static AuxChannelConfig sanitizeAuxChannelConfig(const AuxChannelConfig &cfg);

    std::atomic<bool> showAuxChannelBar{true};
    mutable std::mutex auxChannels_mutex;
    std::vector<AuxChannelEntry> auxChannels;
    std::array<std::atomic<int>, kMaxAuxChannels> auxSlotChannelIndices{};
    std::array<std::atomic<uint32_t>, kMaxAuxChannels> auxSlotValidFromTrack{};
    std::array<std::array<float, DATA_CACHE_SIZE_TRACKS>, kMaxAuxChannels> auxChannelValues{};

    std::mutex messageQueue_mutex;
    std::queue<String> messages;
    std::queue<String> spikes;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR(LfpLatencyProcessor);
};

#endif // LFPLATENCYPROCESSOR_H_INCLUDED
