#include "MelonDSAudio.h"
#include "MicInputOboeCallback.h"
#include "mic_blow.h"
#include "OboeCallback.h"
#include "pitchsafe/PitchSafeProcessor.h"
#include <oboe/Oboe.h>
#include <algorithm>
#include <atomic>
#include <chrono>
#include <cmath>
#include <cstring>
#include <deque>
#include <mutex>
#include <vector>

#define MIC_BUFFER_SIZE 2048

namespace
{
constexpr int kAudioSampleRate = 48000;
constexpr int kAudioChannels = 2;
constexpr size_t kMaxStretchedBufferFrames = 48000; // 1.0s stereo cap to prevent unbounded drift
constexpr int kDrainChunkFrames = 2048;

std::mutex pitchSafeMutex;
pitchsafe::PitchSafeProcessor pitchSafeProcessor;
std::atomic<bool> pitchSafeStretchingActive{false};
std::atomic<bool> lightModeActive{false};
std::atomic<bool> audioQueueActive{false};

bool currentFastForwardEnabled = false;
float currentFastForwardMultiplier = 1.0f;
bool lastAppliedStretching = false;
float lastAppliedSpeed = 1.0f;
bool lastAppliedLightMode = false;
float lastAppliedLightSpeed = 1.0f;
float currentEffectiveSpeed = 1.0f;

std::deque<melonDS::s16> stretchedPcmQueue;
std::vector<melonDS::s16> drainScratchBuffer;
std::vector<melonDS::s16> stretchedScratchBuffer;
bool hasLastDrainTime = false;
std::chrono::steady_clock::time_point lastDrainTime;

// Lightweight fast-forward fallback (used when pitchsafe is off): a fractional
// area-averaging decimator that converts the overproduced core PCM down to
// real-time rate so the Oboe callback never reads discontinuous buffer chunks.
// State is carried across calls; all fields are guarded by pitchSafeMutex.
double decimStep = 2.0;
double decimSumL = 0.0;
double decimSumR = 0.0;
double decimWeight = 0.0;
double decimWindowRemaining = 2.0;
double lightMeasuredSpeed = 2.0;

void resetDecimatorLocked()
{
    decimSumL = 0.0;
    decimSumR = 0.0;
    decimWeight = 0.0;
    decimWindowRemaining = decimStep;
}

void clearPitchSafeBuffersLocked()
{
    stretchedPcmQueue.clear();
    hasLastDrainTime = false;
    resetDecimatorLocked();
}

// Averages the drained PCM by factor `step` (input frames per output frame)
// into stretchedScratchBuffer. Returns the number of output frames produced.
size_t decimatePcm16Locked(const melonDS::s16* input, size_t inputFrames, double step)
{
    decimStep = step;
    stretchedScratchBuffer.clear();

    for (size_t i = 0; i < inputFrames; ++i)
    {
        const double inL = input[i * kAudioChannels];
        const double inR = input[i * kAudioChannels + 1];
        double remain = 1.0;
        while (remain > 0.0)
        {
            const double take = std::min(remain, decimWindowRemaining);
            decimSumL += take * inL;
            decimSumR += take * inR;
            decimWeight += take;
            decimWindowRemaining -= take;
            remain -= take;
            if (decimWindowRemaining < 1e-9)
            {
                const double invWeight = decimWeight > 0.0 ? 1.0 / decimWeight : 0.0;
                const double outL = std::clamp(decimSumL * invWeight, -32768.0, 32767.0);
                const double outR = std::clamp(decimSumR * invWeight, -32768.0, 32767.0);
                stretchedScratchBuffer.push_back(static_cast<melonDS::s16>(std::lround(outL)));
                stretchedScratchBuffer.push_back(static_cast<melonDS::s16>(std::lround(outR)));
                decimSumL = 0.0;
                decimSumR = 0.0;
                decimWeight = 0.0;
                decimWindowRemaining = decimStep;
            }
        }
    }

    return stretchedScratchBuffer.size() / kAudioChannels;
}

void syncPitchSafeConfigLocked(bool soundEnabled, bool pitchSafeEnabled)
{
    if (!pitchSafeProcessor.isInitialized())
    {
        pitchSafeProcessor.init(kAudioSampleRate, kAudioChannels, pitchsafe::PitchSafePreset::lowLatencyGame());
    }

    const float effectiveSpeed = currentFastForwardEnabled
        ? (currentFastForwardMultiplier > 0.0f ? currentFastForwardMultiplier : -1.0f)
        : 1.0f;
    const bool lockEnabled = soundEnabled && pitchSafeEnabled;

    pitchSafeProcessor.setSpeed(effectiveSpeed, lockEnabled);
    const bool nextStretching = pitchSafeProcessor.isStretchingEnabled();

    // Light mode: fast-forward is on (fixed multiplier > 1.02, or unlimited)
    // but pitchsafe is disabled. The drain path still runs, feeding the queue
    // through the cheap decimator instead of SoundTouch.
    const bool nextLightMode = soundEnabled && !pitchSafeEnabled && currentFastForwardEnabled &&
        (effectiveSpeed <= 0.0f || effectiveSpeed > 1.02f);

    const bool speedChanged = (nextStretching != lastAppliedStretching) ||
        (nextStretching && (
            (effectiveSpeed <= 0.0f) != (lastAppliedSpeed <= 0.0f) ||
            (effectiveSpeed > 0.0f && std::fabs(effectiveSpeed - lastAppliedSpeed) > 0.01f)
        ));

    const bool lightSpeedChanged = (nextLightMode != lastAppliedLightMode) ||
        (nextLightMode && (
            (effectiveSpeed <= 0.0f) != (lastAppliedLightSpeed <= 0.0f) ||
            (effectiveSpeed > 0.0f && std::fabs(effectiveSpeed - lastAppliedLightSpeed) > 0.01f)
        ));

    if (speedChanged || lightSpeedChanged)
    {
        clearPitchSafeBuffersLocked();
    }

    lastAppliedStretching = nextStretching;
    lastAppliedSpeed = effectiveSpeed;
    lastAppliedLightMode = nextLightMode;
    lastAppliedLightSpeed = effectiveSpeed;
    currentEffectiveSpeed = effectiveSpeed;
    pitchSafeStretchingActive.store(nextStretching, std::memory_order_release);
    lightModeActive.store(nextLightMode, std::memory_order_release);
    audioQueueActive.store(nextStretching || nextLightMode, std::memory_order_release);
}
} // namespace

std::weak_ptr<MelonDSAndroid::MelonInstance> activeInstance;

std::shared_ptr<oboe::AudioStream> audioStream;
std::shared_ptr<OboeCallback> outputCallback;
std::shared_ptr<oboe::StabilizedCallback> stabilizedOutputCallback;

std::shared_ptr<oboe::AudioStream> micInputStream;
std::shared_ptr<MicInputOboeCallback> micInputCallback;

MelonDSAndroid::AudioSettings currentAudioSettings;
std::mutex micBufferMutex;
int actualMicSource = 0;
bool isMicInputEnabled = true;
bool isMicOn = false;
int micBufferReadPos = 0;

namespace MelonDSAndroid
{
    // AUDIO OUTPUT

    void resetAudioOutputStream();

    void setupAudioOutputStream(int audioLatency, int volume)
    {
        oboe::PerformanceMode performanceMode;
        switch (audioLatency) {
            case 0:
                performanceMode = oboe::PerformanceMode::LowLatency;
                break;
            case 1:
                performanceMode = oboe::PerformanceMode::None;
                break;
            case 2:
                performanceMode = oboe::PerformanceMode::PowerSaving;
                break;
            default:
                performanceMode = oboe::PerformanceMode::None;
        }

        outputCallback = std::make_shared<OboeCallback>(volume, resetAudioOutputStream);
        stabilizedOutputCallback = std::make_shared<oboe::StabilizedCallback>(outputCallback.get());

        outputCallback->activeInstance = activeInstance;

        oboe::AudioStreamBuilder streamBuilder;
        streamBuilder.setChannelCount(2);
        streamBuilder.setSampleRate(48000);
        streamBuilder.setFormat(oboe::AudioFormat::I16);
        streamBuilder.setFormatConversionAllowed(true);
        streamBuilder.setDirection(oboe::Direction::Output);
        streamBuilder.setPerformanceMode(performanceMode);
        streamBuilder.setSharingMode(oboe::SharingMode::Shared);
        streamBuilder.setUsage(oboe::Usage::Game);
        streamBuilder.setDataCallback(stabilizedOutputCallback);
        streamBuilder.setErrorCallback(stabilizedOutputCallback);

        oboe::Result result = streamBuilder.openStream(audioStream);
        audioStream->setPerformanceHintEnabled(true);
        audioStream->setBufferSizeInFrames(std::min(audioStream->getBufferCapacityInFrames(), 2048));
        if (result != oboe::Result::OK) {
            Log(Error, "Failed to init audio stream");
            outputCallback = nullptr;
            stabilizedOutputCallback = nullptr;
        }
    }

    void cleanupAudioOutputStream()
    {
        if (audioStream) {
            if (audioStream->getState() < oboe::StreamState::Closing) {
                audioStream->requestStop();
                audioStream->close();
            }

            audioStream = nullptr;
            outputCallback = nullptr;
            stabilizedOutputCallback = nullptr;
        }
    }

    void resetAudioOutputStream()
    {
        cleanupAudioOutputStream();
        setupAudioOutputStream(currentAudioSettings.audioLatency, currentAudioSettings.volume);
        if (audioStream) {
            audioStream->requestStart();
        }
    }

    // MICROPHONE

    void setupMicInputStream()
    {
        micInputCallback = std::make_shared<MicInputOboeCallback>(MIC_BUFFER_SIZE, micBufferMutex);
        oboe::AudioStreamBuilder micStreamBuilder;
        micStreamBuilder.setChannelCount(1);
        micStreamBuilder.setFramesPerCallback(1024);
        micStreamBuilder.setSampleRate(48000);
        micStreamBuilder.setFormat(oboe::AudioFormat::I16);
        micStreamBuilder.setFormatConversionAllowed(true);
        micStreamBuilder.setDirection(oboe::Direction::Input);
        micStreamBuilder.setInputPreset(oboe::InputPreset::VoiceRecognition);
        micStreamBuilder.setPerformanceMode(oboe::PerformanceMode::None);
        micStreamBuilder.setSharingMode(oboe::SharingMode::Exclusive);
        micStreamBuilder.setUsage(oboe::Usage::Game);
        micStreamBuilder.setDataCallback(micInputCallback);

        oboe::Result micResult = micStreamBuilder.openStream(micInputStream);
        if (micResult != oboe::Result::OK)
        {
            actualMicSource = 1;
            Log(Error, "Failed to init mic audio stream");
            micInputCallback = nullptr;
        }
    }

    void cleanupMicInputStream()
    {
        if (micInputStream)
        {
            micInputStream->requestStop();
            micInputStream->close();

            micInputStream = nullptr;

            std::lock_guard<std::mutex> lock(micBufferMutex);
            micInputCallback = nullptr;
        }
    }

    void startMicStreamIfAllowed()
    {
        if (actualMicSource == 2 && micInputStream && isMicInputEnabled && isMicOn)
            micInputStream->requestStart();
    }

    void userEnableMic()
    {
        isMicInputEnabled = true;
        startMicStreamIfAllowed();
    }

    void userDisableMic()
    {
        isMicInputEnabled = false;
        if (micInputStream)
            micInputStream->requestStop();
    }

    void enableMic()
    {
        isMicOn = true;
        startMicStreamIfAllowed();
    }

    void disableMic()
    {
        isMicOn = false;
        if (micInputStream)
            micInputStream->requestStop();
    }

    int readMic(s16* data, int maxlength)
    {
        int micSource = actualMicSource;
        if (!isMicInputEnabled)
        {
            micSource = 0;
        }

        if (micSource == 0)
        {
            memset(data, 0, maxlength * sizeof(s16));
            return maxlength;
        }

        int micBufferLength;
        s16* micBuffer;

        if (micSource == 2)
        {
            micBufferMutex.lock();
            if (!micInputCallback)
            {
                micBufferMutex.unlock();
                memset(data, 0, maxlength * sizeof(s16));
                return maxlength;
            }
            micBufferLength = MIC_BUFFER_SIZE / sizeof(s16);
            micBuffer = micInputCallback->buffer;
        }
        else
        {
            micBufferLength = sizeof(mic_blow) / sizeof(s16);
            micBuffer = (s16*) &mic_blow[0];
        }

        int readlength = 0;
        while (readlength < maxlength)
        {
            int thislen = maxlength - readlength;
            if ((micBufferReadPos + thislen) > micBufferLength)
                thislen = micBufferLength - micBufferReadPos;

            if (micSource == 2)
            {
                if (thislen > micInputCallback->bufferCount)
                    thislen = micInputCallback->bufferCount;

                micInputCallback->bufferCount -= thislen;
            }

            if (!thislen)
                break;

            memcpy(data, &micBuffer[micBufferReadPos], thislen * sizeof(s16));
            data += thislen;
            micBufferReadPos += thislen;
            if (micBufferReadPos >= micBufferLength)
                micBufferReadPos -= micBufferLength;

            readlength += thislen;
        }

        if (micSource == 2)
            micBufferMutex.unlock();

        return readlength;
    }

    // GENERAL

    void setupAudio(AudioSettings audioSettings)
    {
        isMicOn = false;
        actualMicSource = audioSettings.micSource;
        currentAudioSettings = audioSettings;

        {
            std::lock_guard<std::mutex> lock(pitchSafeMutex);
            currentFastForwardEnabled = false;
            lastAppliedStretching = false;
            lastAppliedSpeed = 1.0f;
            lastAppliedLightMode = false;
            lastAppliedLightSpeed = 1.0f;
            pitchSafeProcessor.init(kAudioSampleRate, kAudioChannels, pitchsafe::PitchSafePreset::lowLatencyGame());
            clearPitchSafeBuffersLocked();
            syncPitchSafeConfigLocked(audioSettings.soundEnabled, audioSettings.pitchSafeEnabled);
        }

        if (audioSettings.soundEnabled)
            setupAudioOutputStream(audioSettings.audioLatency, audioSettings.volume);

        if (audioSettings.micSource == 2)
            setupMicInputStream();
    }

    void updateAudioSettings(AudioSettings audioSettings)
    {
        if (audioSettings.soundEnabled && currentAudioSettings.volume > 0) {
            if (!audioStream) {
                setupAudioOutputStream(audioSettings.audioLatency, audioSettings.volume);
            } else if (currentAudioSettings.audioLatency != audioSettings.audioLatency || currentAudioSettings.volume != audioSettings.volume) {
                // Recreate audio stream with new settings
                cleanupAudioOutputStream();
                setupAudioOutputStream(audioSettings.audioLatency, audioSettings.volume);
            }
        } else if (audioStream) {
            cleanupAudioOutputStream();
        }

        int oldMicSource = actualMicSource;
        actualMicSource = audioSettings.micSource;

        if (oldMicSource == 2 && audioSettings.micSource != 2) {
            // No longer using device mic. Destroy stream
            cleanupMicInputStream();
        } else if (oldMicSource != 2 && audioSettings.micSource == 2) {
            // Now using device mic. Setup stream
            setupMicInputStream();
        }

        currentAudioSettings = audioSettings;

        {
            std::lock_guard<std::mutex> lock(pitchSafeMutex);
            syncPitchSafeConfigLocked(audioSettings.soundEnabled, audioSettings.pitchSafeEnabled);
        }
    }

    void setAudioActiveInstance(std::shared_ptr<MelonInstance> instance)
    {
        activeInstance = instance;
        if (outputCallback)
            outputCallback->activeInstance = activeInstance;

        std::lock_guard<std::mutex> lock(pitchSafeMutex);
        pitchSafeProcessor.reset();
        clearPitchSafeBuffersLocked();
    }

    void cleanupAudio()
    {
        cleanupAudioOutputStream();
        cleanupMicInputStream();

        std::lock_guard<std::mutex> lock(pitchSafeMutex);
        pitchSafeStretchingActive.store(false, std::memory_order_release);
        lightModeActive.store(false, std::memory_order_release);
        audioQueueActive.store(false, std::memory_order_release);
        currentFastForwardEnabled = false;
        pitchSafeProcessor.setSpeed(1.0f, false);
        clearPitchSafeBuffersLocked();
    }

    void startAudio()
    {
        if (audioStream)
            audioStream->requestStart();

        startMicStreamIfAllowed();
    }

    void pauseAudio()
    {
        if (audioStream)
            audioStream->requestPause();

        if (micInputStream)
            micInputStream->requestStop();

        std::lock_guard<std::mutex> lock(pitchSafeMutex);
        pitchSafeProcessor.reset();
        clearPitchSafeBuffersLocked();
    }

    void resetAudio()
    {
        std::lock_guard<std::mutex> lock(pitchSafeMutex);
        pitchSafeProcessor.reset();
        clearPitchSafeBuffersLocked();
    }

    void setFastForwardSpeedState(bool enabled, float multiplier)
    {
        std::lock_guard<std::mutex> lock(pitchSafeMutex);
        currentFastForwardEnabled = enabled;
        currentFastForwardMultiplier = multiplier;
        syncPitchSafeConfigLocked(currentAudioSettings.soundEnabled, currentAudioSettings.pitchSafeEnabled);
    }

    bool isPitchSafeStretchingActive()
    {
        return pitchSafeStretchingActive.load(std::memory_order_acquire);
    }

    bool isAudioQueueActive()
    {
        return audioQueueActive.load(std::memory_order_acquire);
    }

    void processEmulatorAudio(MelonInstance& instance)
    {
        if (!audioQueueActive.load(std::memory_order_acquire))
        {
            return;
        }

        std::lock_guard<std::mutex> lock(pitchSafeMutex);
        if (!audioQueueActive.load(std::memory_order_relaxed))
        {
            return;
        }

        const auto now = std::chrono::steady_clock::now();
        double elapsedWallSec = 0.0;
        if (hasLastDrainTime)
        {
            elapsedWallSec = std::chrono::duration<double>(now - lastDrainTime).count();
        }
        lastDrainTime = now;
        hasLastDrainTime = true;

        drainScratchBuffer.clear();
        s16 chunk[kDrainChunkFrames * kAudioChannels];
        while (true)
        {
            const int readFrames = instance.readAudioOutput(chunk, kDrainChunkFrames);
            if (readFrames <= 0)
            {
                break;
            }
            drainScratchBuffer.insert(
                drainScratchBuffer.end(),
                chunk,
                chunk + static_cast<size_t>(readFrames) * kAudioChannels
            );
            if (readFrames < kDrainChunkFrames)
            {
                break;
            }
        }

        const size_t totalInputFrames = drainScratchBuffer.size() / kAudioChannels;
        if (totalInputFrames == 0)
        {
            return;
        }

        size_t outFrames = 0;
        if (pitchSafeStretchingActive.load(std::memory_order_relaxed))
        {
            const size_t bufferedFrames = stretchedPcmQueue.size() / kAudioChannels;
            outFrames = pitchSafeProcessor.processPcm16(
                drainScratchBuffer.data(),
                totalInputFrames,
                elapsedWallSec,
                bufferedFrames,
                stretchedScratchBuffer
            );
        }
        else
        {
            // Light mode: decimate by the fixed multiplier, or by an EMA of the
            // measured production rate when fast-forward is unlimited.
            double step;
            if (currentEffectiveSpeed > 0.0f)
            {
                step = currentEffectiveSpeed;
            }
            else
            {
                if (elapsedWallSec > 0.001)
                {
                    const double measured =
                        (static_cast<double>(totalInputFrames) / kAudioSampleRate) / elapsedWallSec;
                    if (measured > 1.0)
                    {
                        lightMeasuredSpeed = std::clamp(lightMeasuredSpeed * 0.7 + measured * 0.3, 1.05, 16.0);
                    }
                }
                step = lightMeasuredSpeed;
            }
            outFrames = decimatePcm16Locked(drainScratchBuffer.data(), totalInputFrames, step);
        }

        if (outFrames > 0)
        {
            stretchedPcmQueue.insert(
                stretchedPcmQueue.end(),
                stretchedScratchBuffer.begin(),
                stretchedScratchBuffer.end()
            );

            const size_t maxSamples = kMaxStretchedBufferFrames * kAudioChannels;
            if (stretchedPcmQueue.size() > maxSamples)
            {
                const size_t excess = stretchedPcmQueue.size() - maxSamples;
                stretchedPcmQueue.erase(stretchedPcmQueue.begin(), stretchedPcmQueue.begin() + static_cast<std::ptrdiff_t>(excess));
            }
        }
    }

    int readStretchedAudio(s16* buffer, int maxFrames)
    {
        if (buffer == nullptr || maxFrames <= 0)
        {
            return 0;
        }

        std::lock_guard<std::mutex> lock(pitchSafeMutex);
        if (!audioQueueActive.load(std::memory_order_relaxed))
        {
            return -1;
        }

        const size_t availableFrames = stretchedPcmQueue.size() / kAudioChannels;
        const size_t framesToRead = std::min(static_cast<size_t>(maxFrames), availableFrames);
        const size_t samplesToRead = framesToRead * kAudioChannels;

        for (size_t i = 0; i < samplesToRead; ++i)
        {
            buffer[i] = stretchedPcmQueue.front();
            stretchedPcmQueue.pop_front();
        }

        return static_cast<int>(framesToRead);
    }
}