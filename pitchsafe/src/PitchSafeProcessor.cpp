#include "pitchsafe/PitchSafeProcessor.h"
#include "SoundTouch.h"

#include <algorithm>
#include <cmath>
#include <cstring>

namespace pitchsafe {

namespace {
constexpr float kNormalSpeedEpsilon = 0.02f;
constexpr float kSpeedChangeEpsilon = 0.01f;
constexpr double kTargetBufferSec = 0.075;
constexpr double kBufferKp = 1.4;
constexpr double kMaxBufferCorr = 0.08;
constexpr double kMinTempo = 0.20;
constexpr double kMaxTempo = 8.50;
constexpr double kDefaultUnlimitedSpeed = 2.0;
constexpr size_t kDrainChunkFrames = 512;
} // namespace

PitchSafeProcessor::PitchSafeProcessor() = default;

PitchSafeProcessor::~PitchSafeProcessor() = default;

void PitchSafeProcessor::init(int sampleRate, int channels, const PitchSafePreset& preset) {
    sampleRate_ = std::max(8000, sampleRate);
    channels_ = std::clamp(channels, 1, 8);
    preset_ = preset;

    if (!soundTouch_) {
        soundTouch_ = std::make_unique<soundtouch::SoundTouch>();
    }

    applyPreset();
    initialized_ = true;
    reset();
}

void PitchSafeProcessor::applyPreset() {
    if (!soundTouch_) {
        return;
    }

    soundTouch_->setSampleRate(static_cast<unsigned int>(sampleRate_));
    soundTouch_->setChannels(static_cast<unsigned int>(channels_));
    soundTouch_->setPitchSemiTones(0.0);
    soundTouch_->setRate(1.0);
    soundTouch_->setTempo(1.0);
    soundTouch_->setSetting(SETTING_USE_AA_FILTER, preset_.useAaFilter ? 1 : 0);
    soundTouch_->setSetting(SETTING_USE_QUICKSEEK, preset_.useQuickSeek ? 1 : 0);
    soundTouch_->setSetting(SETTING_SEQUENCE_MS, preset_.sequenceMs);
    soundTouch_->setSetting(SETTING_SEEKWINDOW_MS, preset_.seekWindowMs);
    soundTouch_->setSetting(SETTING_OVERLAP_MS, preset_.overlapMs);
}

void PitchSafeProcessor::setSpeed(float speed, bool pitchLock) {
    const bool nextHasFixedTarget = speed > 0.0f;
    const float nextTargetSpeed = nextHasFixedTarget ? speed : 0.0f;
    const bool nextStretchingEnabled =
        pitchLock && (!nextHasFixedTarget || std::fabs(nextTargetSpeed - 1.0f) > kNormalSpeedEpsilon);

    const bool stateChanged =
        (nextStretchingEnabled != stretchingEnabled_) ||
        (nextHasFixedTarget != hasFixedTarget_) ||
        (nextHasFixedTarget && std::fabs(nextTargetSpeed - targetSpeed_) > kSpeedChangeEpsilon);

    targetSpeed_ = nextTargetSpeed;
    hasFixedTarget_ = nextHasFixedTarget;
    pitchLockEnabled_ = pitchLock;
    stretchingEnabled_ = nextStretchingEnabled;

    if (stateChanged) {
        reset();
    }
}

bool PitchSafeProcessor::isInitialized() const {
    return initialized_;
}

bool PitchSafeProcessor::isStretchingEnabled() const {
    return stretchingEnabled_;
}

void PitchSafeProcessor::reset() {
    if (soundTouch_) {
        soundTouch_->clear();
        soundTouch_->setTempo(1.0);
    }

    if (stretchingEnabled_) {
        emaSpeed_ = hasFixedTarget_
            ? std::clamp(static_cast<double>(targetSpeed_), kMinTempo, kMaxTempo)
            : kDefaultUnlimitedSpeed;
    } else {
        emaSpeed_ = 1.0;
    }

    lastAppliedTempo_ = 1.0;
    accumWallSec_ = 0.0;
    accumInputFrames_ = 0;
}

size_t PitchSafeProcessor::processPcm16(
    const int16_t* input,
    size_t inputFrames,
    double elapsedWallSec,
    size_t bufferedOutputFrames,
    std::vector<int16_t>& outSamples
) {
    outSamples.clear();
    if (input == nullptr || inputFrames == 0) {
        return 0;
    }

    if (!initialized_ || !soundTouch_ || !stretchingEnabled_) {
        const size_t sampleCount = inputFrames * static_cast<size_t>(channels_);
        outSamples.resize(sampleCount);
        std::memcpy(outSamples.data(), input, sampleCount * sizeof(int16_t));
        return inputFrames;
    }

    if (elapsedWallSec > 0.0 && elapsedWallSec < 0.25) {
        accumWallSec_ += elapsedWallSec;
        accumInputFrames_ += inputFrames;

        if (accumWallSec_ >= 0.002) {
            const double inputAudioSec =
                static_cast<double>(accumInputFrames_) / static_cast<double>(sampleRate_);
            const double instSpeed = std::clamp(inputAudioSec / accumWallSec_, kMinTempo, kMaxTempo);
            emaSpeed_ = emaSpeed_ * 0.85 + instSpeed * 0.15;
            accumWallSec_ = 0.0;
            accumInputFrames_ = 0;
        }
    }

    const double bufSec =
        static_cast<double>(bufferedOutputFrames) / static_cast<double>(sampleRate_);
    const double bufCorrection =
        1.0 + std::clamp((bufSec - kTargetBufferSec) * kBufferKp, -kMaxBufferCorr, kMaxBufferCorr);

    const double effectiveTempo = std::clamp(emaSpeed_ * bufCorrection, kMinTempo, kMaxTempo);
    if (std::fabs(effectiveTempo - lastAppliedTempo_) > 0.005) {
        soundTouch_->setTempo(effectiveTempo);
        lastAppliedTempo_ = effectiveTempo;
    }
    soundTouch_->putSamples(
        reinterpret_cast<const soundtouch::SAMPLETYPE*>(input),
        static_cast<unsigned int>(inputFrames)
    );

    drainSoundTouch(outSamples);
    return outSamples.size() / static_cast<size_t>(channels_);
}

size_t PitchSafeProcessor::flush(std::vector<int16_t>& outSamples) {
    outSamples.clear();
    if (!initialized_ || !soundTouch_ || !stretchingEnabled_) {
        return 0;
    }

    soundTouch_->flush();
    drainSoundTouch(outSamples);
    return outSamples.size() / static_cast<size_t>(channels_);
}

void PitchSafeProcessor::drainSoundTouch(std::vector<int16_t>& outSamples) {
    if (!soundTouch_) {
        return;
    }

    const size_t chunkSamples = kDrainChunkFrames * static_cast<size_t>(channels_);
    if (scratchBuffer_.size() < chunkSamples) {
        scratchBuffer_.resize(chunkSamples);
    }

    while (true) {
        const unsigned int receivedFrames = soundTouch_->receiveSamples(
            reinterpret_cast<soundtouch::SAMPLETYPE*>(scratchBuffer_.data()),
            static_cast<unsigned int>(kDrainChunkFrames)
        );
        if (receivedFrames == 0) {
            break;
        }
        const size_t count = static_cast<size_t>(receivedFrames) * static_cast<size_t>(channels_);
        outSamples.insert(outSamples.end(), scratchBuffer_.data(), scratchBuffer_.data() + count);
    }
}

} // namespace pitchsafe
