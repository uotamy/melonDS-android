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
#include <condition_variable>
#include <cstring>
#include <mutex>
#include <thread>
#include <vector>

#define MIC_BUFFER_SIZE 2048

namespace
{
constexpr int kAudioSampleRate = 48000;
constexpr int kAudioChannels = 2;
constexpr size_t kRawInputCapacityFrames = 24000;       // 0.5s raw buffer for worker
constexpr size_t kStretchedCapacityFrames = 48000;      // 1.0s stretched ring capacity
constexpr size_t kMaxStretchedBufferFrames = 16384;     // ~0.34s soft cap during FF
constexpr size_t kTargetStretchedBufferFrames = 8192;   // ~0.17s target after overflow trim
constexpr size_t kMaxBypassBufferFrames = 2880;         // 60ms cap when PitchSafe is OFF
constexpr size_t kTargetBypassBufferFrames = 1440;      // 30ms target after crossfade skip
constexpr size_t kCrossfadeFrames = 128;                // ~2.6ms anti-crackle crossfade
constexpr int kDrainChunkFrames = 2048;

enum class FastForwardAudioMode : int
{
    Passthrough = 0,
    PitchSafe = 1,
    AntiCrackleBypass = 2,
};

struct PcmRingBuffer
{
    std::vector<melonDS::s16> data;
    size_t capacityFrames = 0;
    size_t readFrame = 0;
    size_t writeFrame = 0;
    size_t countFrames = 0;
    int channels = kAudioChannels;

    void init(size_t maxFrames, int numChannels)
    {
        channels = numChannels;
        capacityFrames = maxFrames;
        data.assign(maxFrames * static_cast<size_t>(numChannels), 0);
        clear();
    }

    void clear()
    {
        readFrame = 0;
        writeFrame = 0;
        countFrames = 0;
    }

    size_t sizeFrames() const
    {
        return countFrames;
    }

    void discardFrames(size_t frames)
    {
        const size_t toDrop = std::min(frames, countFrames);
        readFrame = (readFrame + toDrop) % capacityFrames;
        countFrames -= toDrop;
    }

    void pushFrames(const melonDS::s16* src, size_t frames)
    {
        if (frames == 0 || capacityFrames == 0 || src == nullptr)
        {
            return;
        }
        if (frames >= capacityFrames)
        {
            src += (frames - capacityFrames) * static_cast<size_t>(channels);
            frames = capacityFrames;
            clear();
        }
        else if (countFrames + frames > capacityFrames)
        {
            discardFrames((countFrames + frames) - capacityFrames);
        }

        const size_t firstFrames = std::min(frames, capacityFrames - writeFrame);
        std::memcpy(
            data.data() + writeFrame * static_cast<size_t>(channels),
            src,
            firstFrames * static_cast<size_t>(channels) * sizeof(melonDS::s16)
        );
        const size_t remainingFrames = frames - firstFrames;
        if (remainingFrames > 0)
        {
            std::memcpy(
                data.data(),
                src + firstFrames * static_cast<size_t>(channels),
                remainingFrames * static_cast<size_t>(channels) * sizeof(melonDS::s16)
            );
        }
        writeFrame = (writeFrame + frames) % capacityFrames;
        countFrames += frames;
    }

    size_t popFrames(melonDS::s16* dst, size_t maxFrames)
    {
        const size_t toRead = std::min(maxFrames, countFrames);
        if (toRead == 0)
        {
            return 0;
        }

        const size_t firstFrames = std::min(toRead, capacityFrames - readFrame);
        if (dst != nullptr)
        {
            std::memcpy(
                dst,
                data.data() + readFrame * static_cast<size_t>(channels),
                firstFrames * static_cast<size_t>(channels) * sizeof(melonDS::s16)
            );
            const size_t remainingFrames = toRead - firstFrames;
            if (remainingFrames > 0)
            {
                std::memcpy(
                    dst + firstFrames * static_cast<size_t>(channels),
                    data.data(),
                    remainingFrames * static_cast<size_t>(channels) * sizeof(melonDS::s16)
                );
            }
        }
        readFrame = (readFrame + toRead) % capacityFrames;
        countFrames -= toRead;
        return toRead;
    }

    void trimWithCrossfade(size_t targetFrames, size_t fadeFrames)
    {
        if (countFrames <= targetFrames || capacityFrames == 0)
        {
            return;
        }
        const size_t dropFrames = countFrames - targetFrames;
        if (dropFrames >= fadeFrames && targetFrames >= fadeFrames && fadeFrames > 0)
        {
            const int32_t denom = static_cast<int32_t>(fadeFrames);
            for (size_t i = 0; i < fadeFrames; ++i)
            {
                const size_t oldIdx = ((readFrame + i) % capacityFrames) * static_cast<size_t>(channels);
                const size_t newIdx = ((readFrame + dropFrames + i) % capacityFrames) * static_cast<size_t>(channels);
                const int32_t wNew = static_cast<int32_t>(i);
                const int32_t wOld = denom - wNew;
                for (int ch = 0; ch < channels; ++ch)
                {
                    const int32_t mixed = (static_cast<int32_t>(data[oldIdx + ch]) * wOld +
                                           static_cast<int32_t>(data[newIdx + ch]) * wNew) / denom;
                    data[newIdx + ch] = static_cast<melonDS::s16>(mixed);
                }
            }
        }
        discardFrames(dropFrames);
    }
};

std::mutex controlMutex;
std::mutex rawMutex;
std::mutex outputMutex;
std::condition_variable workerCv;
std::thread pitchSafeWorkerThread;

std::atomic<int> ffAudioMode{static_cast<int>(FastForwardAudioMode::Passthrough)};
std::atomic<uint64_t> activeEpoch{1};

bool currentFastForwardEnabled = false;
float currentFastForwardMultiplier = 1.0f;
FastForwardAudioMode lastAppliedMode = FastForwardAudioMode::Passthrough;
float lastAppliedSpeed = 1.0f;
bool lastAppliedLight = false;

PcmRingBuffer rawInputRing;
double rawWallSecAccum = 0.0;
bool workerStop = false;
bool workerResetRequested = false;
uint64_t workerTargetEpoch = 1;
float workerTargetSpeed = 1.0f;
bool workerTargetPitchLock = false;
bool workerTargetLight = false;

PcmRingBuffer stretchedOutputRing;
uint64_t outputEpoch = 1;

// Emulation-thread-only drain timing state
bool hasLastDrainTime = false;
std::chrono::steady_clock::time_point lastDrainTime;

void pitchSafeWorkerLoop()
{
    pitchsafe::PitchSafeProcessor workerProcessor;
    workerProcessor.init(kAudioSampleRate, kAudioChannels, pitchsafe::PitchSafePreset::lowLatencyGame());
    std::vector<melonDS::s16> workerInputScratch;
    std::vector<melonDS::s16> workerOutputScratch;
    uint64_t localEpoch = 0;

    while (true)
    {
        uint64_t jobEpoch = 0;
        float jobSpeed = 1.0f;
        bool jobPitchLock = false;
        bool jobLight = false;
        bool needReset = false;
        double elapsedWall = 0.0;
        size_t frames = 0;

        {
            std::unique_lock<std::mutex> lock(rawMutex);
            workerCv.wait(lock, [] {
                return workerStop || workerResetRequested ||
                       (workerTargetPitchLock && rawInputRing.sizeFrames() > 0);
            });

            if (workerStop)
            {
                break;
            }

            jobEpoch = workerTargetEpoch;
            jobSpeed = workerTargetSpeed;
            jobPitchLock = workerTargetPitchLock;
            jobLight = workerTargetLight;
            needReset = workerResetRequested;
            workerResetRequested = false;

            if (jobPitchLock && rawInputRing.sizeFrames() > 0)
            {
                frames = rawInputRing.sizeFrames();
                workerInputScratch.resize(frames * kAudioChannels);
                rawInputRing.popFrames(workerInputScratch.data(), frames);
                elapsedWall = rawWallSecAccum;
                rawWallSecAccum = 0.0;
            }
            else
            {
                rawWallSecAccum = 0.0;
            }
        }

        if (needReset || jobEpoch != localEpoch)
        {
            // setLightEnabled() reconfigures SoundTouch (rate/preset) and
            // resets its state when the mode actually changes.
            workerProcessor.setLightEnabled(jobLight);
            workerProcessor.setSpeed(jobSpeed, jobPitchLock);
            workerProcessor.reset();
            localEpoch = jobEpoch;
        }

        if (!jobPitchLock || frames == 0)
        {
            continue;
        }

        if (jobEpoch != activeEpoch.load(std::memory_order_acquire))
        {
            continue;
        }

        size_t currentBuffered = 0;
        {
            std::lock_guard<std::mutex> outLock(outputMutex);
            if (outputEpoch == jobEpoch)
            {
                currentBuffered = stretchedOutputRing.sizeFrames();
            }
        }

        const size_t stretchedFrames = workerProcessor.processPcm16(
            workerInputScratch.data(),
            frames,
            elapsedWall,
            currentBuffered,
            workerOutputScratch
        );

        if (stretchedFrames > 0 && jobEpoch == activeEpoch.load(std::memory_order_acquire))
        {
            std::lock_guard<std::mutex> outLock(outputMutex);
            if (outputEpoch == jobEpoch)
            {
                stretchedOutputRing.pushFrames(workerOutputScratch.data(), stretchedFrames);
                if (stretchedOutputRing.sizeFrames() > kMaxStretchedBufferFrames)
                {
                    stretchedOutputRing.trimWithCrossfade(kTargetStretchedBufferFrames, kCrossfadeFrames);
                }
            }
        }
    }
}

void startPitchSafeWorkerLocked()
{
    if (pitchSafeWorkerThread.joinable())
    {
        return;
    }

    if (rawInputRing.capacityFrames == 0)
    {
        rawInputRing.init(kRawInputCapacityFrames, kAudioChannels);
    }
    if (stretchedOutputRing.capacityFrames == 0)
    {
        stretchedOutputRing.init(kStretchedCapacityFrames, kAudioChannels);
    }

    {
        std::lock_guard<std::mutex> rawLock(rawMutex);
        workerStop = false;
    }
    pitchSafeWorkerThread = std::thread(pitchSafeWorkerLoop);
}

void stopPitchSafeWorkerLocked()
{
    if (!pitchSafeWorkerThread.joinable())
    {
        return;
    }

    {
        std::lock_guard<std::mutex> rawLock(rawMutex);
        workerStop = true;
    }
    workerCv.notify_all();
    pitchSafeWorkerThread.join();
}

void resetAudioPipelinesLocked(FastForwardAudioMode nextMode, float effectiveSpeed, bool pitchSafeLightEnabled, bool forceReset)
{
    const bool speedChanged = (nextMode == FastForwardAudioMode::PitchSafe) && (
        (effectiveSpeed <= 0.0f) != (lastAppliedSpeed <= 0.0f) ||
        (effectiveSpeed > 0.0f && std::fabs(effectiveSpeed - lastAppliedSpeed) > 0.01f)
    );
    // Toggling lightweight mode while PitchSafe is running must reset the
    // pipelines so the worker reconfigures the processor and queued output
    // produced with the old configuration is dropped.
    const bool lightChanged = (nextMode == FastForwardAudioMode::PitchSafe) &&
        (pitchSafeLightEnabled != lastAppliedLight);

    if (!forceReset && nextMode == lastAppliedMode && !speedChanged && !lightChanged)
    {
        return;
    }

    const uint64_t newEpoch = activeEpoch.fetch_add(1, std::memory_order_acq_rel) + 1;
    const bool pitchLock = (nextMode == FastForwardAudioMode::PitchSafe);

    {
        std::lock_guard<std::mutex> rawLock(rawMutex);
        rawInputRing.clear();
        rawWallSecAccum = 0.0;
        workerTargetEpoch = newEpoch;
        workerTargetSpeed = effectiveSpeed;
        workerTargetPitchLock = pitchLock;
        workerTargetLight = pitchSafeLightEnabled;
        workerResetRequested = true;
    }
    {
        std::lock_guard<std::mutex> outLock(outputMutex);
        stretchedOutputRing.clear();
        outputEpoch = newEpoch;
    }

    hasLastDrainTime = false;
    lastAppliedMode = nextMode;
    lastAppliedSpeed = effectiveSpeed;
    lastAppliedLight = pitchSafeLightEnabled;
    ffAudioMode.store(static_cast<int>(nextMode), std::memory_order_release);
    workerCv.notify_one();
}

void syncFastForwardAudioLocked(bool soundEnabled, bool pitchSafeEnabled, bool pitchSafeLightEnabled, bool forceReset = false)
{
    const bool hasFixedTarget = currentFastForwardMultiplier > 0.0f;
    const float effectiveSpeed = currentFastForwardEnabled
        ? (hasFixedTarget ? currentFastForwardMultiplier : -1.0f)
        : 1.0f;
    const bool fastForwardActive = currentFastForwardEnabled &&
        (!hasFixedTarget || std::fabs(effectiveSpeed - 1.0f) > 0.02f);

    FastForwardAudioMode nextMode = FastForwardAudioMode::Passthrough;
    if (soundEnabled && fastForwardActive)
    {
        nextMode = pitchSafeEnabled
            ? FastForwardAudioMode::PitchSafe
            : FastForwardAudioMode::AntiCrackleBypass;
    }

    resetAudioPipelinesLocked(nextMode, effectiveSpeed, pitchSafeLightEnabled, forceReset);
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
            std::lock_guard<std::mutex> lock(controlMutex);
            currentFastForwardEnabled = false;
            lastAppliedMode = FastForwardAudioMode::Passthrough;
            lastAppliedSpeed = 1.0f;
            lastAppliedLight = false;
            startPitchSafeWorkerLocked();
            syncFastForwardAudioLocked(audioSettings.soundEnabled, audioSettings.pitchSafeEnabled, audioSettings.pitchSafeLightEnabled, true);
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
            std::lock_guard<std::mutex> lock(controlMutex);
            syncFastForwardAudioLocked(audioSettings.soundEnabled, audioSettings.pitchSafeEnabled, audioSettings.pitchSafeLightEnabled);
        }
    }

    void setAudioActiveInstance(std::shared_ptr<MelonInstance> instance)
    {
        activeInstance = instance;
        if (outputCallback)
            outputCallback->activeInstance = activeInstance;

        std::lock_guard<std::mutex> lock(controlMutex);
        syncFastForwardAudioLocked(currentAudioSettings.soundEnabled, currentAudioSettings.pitchSafeEnabled, currentAudioSettings.pitchSafeLightEnabled, true);
    }

    void cleanupAudio()
    {
        cleanupAudioOutputStream();
        cleanupMicInputStream();

        std::lock_guard<std::mutex> lock(controlMutex);
        currentFastForwardEnabled = false;
        syncFastForwardAudioLocked(false, false, false, true);
        stopPitchSafeWorkerLocked();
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

        std::lock_guard<std::mutex> lock(controlMutex);
        syncFastForwardAudioLocked(currentAudioSettings.soundEnabled, currentAudioSettings.pitchSafeEnabled, currentAudioSettings.pitchSafeLightEnabled, true);
    }

    void resetAudio()
    {
        std::lock_guard<std::mutex> lock(controlMutex);
        syncFastForwardAudioLocked(currentAudioSettings.soundEnabled, currentAudioSettings.pitchSafeEnabled, currentAudioSettings.pitchSafeLightEnabled, true);
    }

    void setFastForwardSpeedState(bool enabled, float multiplier)
    {
        std::lock_guard<std::mutex> lock(controlMutex);
        currentFastForwardEnabled = enabled;
        currentFastForwardMultiplier = multiplier;
        syncFastForwardAudioLocked(currentAudioSettings.soundEnabled, currentAudioSettings.pitchSafeEnabled, currentAudioSettings.pitchSafeLightEnabled);
    }

    bool isFastForwardAudioActive()
    {
        return ffAudioMode.load(std::memory_order_acquire) != static_cast<int>(FastForwardAudioMode::Passthrough);
    }

    void processEmulatorAudio(MelonInstance& instance)
    {
        const int modeInt = ffAudioMode.load(std::memory_order_acquire);
        if (modeInt == static_cast<int>(FastForwardAudioMode::Passthrough))
        {
            return;
        }

        // Drain the core's SPU output and push each chunk straight into its
        // destination ring. The previous version first accumulated the whole
        // drain in a scratch vector and then copied it into the ring, so
        // every produced sample was copied three times on the emulation
        // thread (ReadOutput + scratch insert + ring push), at fast-forward
        // production rate. Pushing per chunk removes the scratch copy.
        s16 chunk[kDrainChunkFrames * kAudioChannels];

        if (modeInt == static_cast<int>(FastForwardAudioMode::AntiCrackleBypass))
        {
            const uint64_t expectedEpoch = activeEpoch.load(std::memory_order_acquire);
            bool pushedAny = false;
            while (true)
            {
                const int readFrames = instance.readAudioOutput(chunk, kDrainChunkFrames);
                if (readFrames <= 0)
                {
                    break;
                }

                {
                    std::lock_guard<std::mutex> outLock(outputMutex);
                    if (ffAudioMode.load(std::memory_order_relaxed) != static_cast<int>(FastForwardAudioMode::AntiCrackleBypass) ||
                        outputEpoch != expectedEpoch)
                    {
                        return;
                    }
                    stretchedOutputRing.pushFrames(chunk, static_cast<size_t>(readFrames));
                    pushedAny = true;
                }

                if (readFrames < kDrainChunkFrames)
                {
                    break;
                }
            }

            if (pushedAny)
            {
                std::lock_guard<std::mutex> outLock(outputMutex);
                if (ffAudioMode.load(std::memory_order_relaxed) == static_cast<int>(FastForwardAudioMode::AntiCrackleBypass) &&
                    outputEpoch == expectedEpoch &&
                    stretchedOutputRing.sizeFrames() > kMaxBypassBufferFrames)
                {
                    stretchedOutputRing.trimWithCrossfade(kTargetBypassBufferFrames, kCrossfadeFrames);
                }
            }
            return;
        }

        // PitchSafe mode: feed the worker thread's raw input ring.
        const auto now = std::chrono::steady_clock::now();
        double elapsedWallSec = 0.0;
        if (hasLastDrainTime)
        {
            elapsedWallSec = std::chrono::duration<double>(now - lastDrainTime).count();
        }

        bool pushedAny = false;
        while (true)
        {
            const int readFrames = instance.readAudioOutput(chunk, kDrainChunkFrames);
            if (readFrames <= 0)
            {
                break;
            }

            {
                std::lock_guard<std::mutex> rawLock(rawMutex);
                if (ffAudioMode.load(std::memory_order_relaxed) != static_cast<int>(FastForwardAudioMode::PitchSafe))
                {
                    return;
                }
                if (!pushedAny)
                {
                    // Commit the drain timestamp and accumulate the wall time
                    // in the same critical section as the first push, so the
                    // worker always sees them together.
                    lastDrainTime = now;
                    hasLastDrainTime = true;
                    if (elapsedWallSec > 0.0 && elapsedWallSec < 0.25)
                    {
                        rawWallSecAccum += elapsedWallSec;
                    }
                }
                rawInputRing.pushFrames(chunk, static_cast<size_t>(readFrames));
                pushedAny = true;
            }

            if (readFrames < kDrainChunkFrames)
            {
                break;
            }
        }

        if (pushedAny)
        {
            workerCv.notify_one();
        }
    }

    int readFastForwardAudio(s16* buffer, int maxFrames)
    {
        if (buffer == nullptr || maxFrames <= 0)
        {
            return 0;
        }

        if (ffAudioMode.load(std::memory_order_acquire) == static_cast<int>(FastForwardAudioMode::Passthrough))
        {
            return -1;
        }

        std::lock_guard<std::mutex> outLock(outputMutex);
        if (ffAudioMode.load(std::memory_order_relaxed) == static_cast<int>(FastForwardAudioMode::Passthrough))
        {
            return -1;
        }

        return static_cast<int>(stretchedOutputRing.popFrames(buffer, static_cast<size_t>(maxFrames)));
    }
}