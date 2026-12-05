#ifndef PITCHSAFE_PROCESSOR_H
#define PITCHSAFE_PROCESSOR_H

#include <array>
#include <cstddef>
#include <cstdint>
#include <memory>
#include <vector>

namespace soundtouch {
class SoundTouch;
}

namespace pitchsafe {

struct PitchSafePreset {
    int sequenceMs = 28;
    int seekWindowMs = 10;
    int overlapMs = 6;
    bool useAaFilter = true;
    bool useQuickSeek = true;

    static PitchSafePreset lowLatencyGame() {
        return PitchSafePreset{28, 10, 6, true, true};
    }

    static PitchSafePreset lightweight() {
        return PitchSafePreset{20, 8, 6, false, true};
    }
};

class PitchSafeProcessor {
public:
    PitchSafeProcessor();
    ~PitchSafeProcessor();

    PitchSafeProcessor(const PitchSafeProcessor&) = delete;
    PitchSafeProcessor& operator=(const PitchSafeProcessor&) = delete;

    void init(int sampleRate, int channels, const PitchSafePreset& preset = PitchSafePreset::lowLatencyGame());

    /**
     * Configures target speed multiplier and pitch lock state, matching
     * snes9x-pitchsafe's nativeSetSpeed(speed, pitchLock) semantics.
     *
     * @param speed Speed multiplier (> 0.0 for fixed target such as 0.25..8.0,
     *              or <= 0.0 for unlimited auto-measured fast-forward).
     * @param pitchLock Whether pitch-preserving stretching is enabled.
     */
    void setSpeed(float speed, bool pitchLock);

    /**
     * Enables or disables lightweight mode. When enabled, PCM is downsampled
     * to half the external sample rate before SoundTouch processing (with the
     * cheaper lightweight preset) and upsampled back afterwards, so the
     * external frame interface of processPcm16() is unchanged. Changing the
     * mode reconfigures SoundTouch and resets its state.
     */
    void setLightEnabled(bool enabled);
    bool isLightEnabled() const;

    bool isInitialized() const;
    bool isStretchingEnabled() const;

    void reset();

    /**
     * Feeds interleaved int16 PCM frames and retrieves time-stretched int16 PCM frames.
     * When stretching is disabled, copies input frames unchanged to outSamples.
     *
     * @return Number of output frames written to outSamples.
     */
    size_t processPcm16(
        const int16_t* input,
        size_t inputFrames,
        double elapsedWallSec,
        size_t bufferedOutputFrames,
        std::vector<int16_t>& outSamples
    );

    size_t flush(std::vector<int16_t>& outSamples);

private:
    void applyPreset();
    void drainSoundTouch(std::vector<int16_t>& outSamples);
    int internalSampleRate() const;
    void downsampleToInternal(const int16_t* input, size_t inputFrames);
    void upsampleToExternal(const int16_t* internal, size_t internalFrames, std::vector<int16_t>& outSamples);

    std::unique_ptr<soundtouch::SoundTouch> soundTouch_;
    PitchSafePreset preset_;
    int sampleRate_ = 48000;
    int channels_ = 2;
    bool initialized_ = false;

    float targetSpeed_ = 1.0f;
    bool hasFixedTarget_ = true;
    bool pitchLockEnabled_ = true;
    bool stretchingEnabled_ = false;

    double emaSpeed_ = 1.0;
    double lastAppliedTempo_ = 1.0;
    double accumWallSec_ = 0.0;
    size_t accumInputFrames_ = 0;

    bool lightEnabled_ = false;
    // Light mode resampling state (frames are stored per channel, up to 8).
    bool hasPendingFrame_ = false;
    std::array<int16_t, 8> pendingFrame_{};
    bool hasUpsamplePrev_ = false;
    std::array<int16_t, 8> upsamplePrev_{};

    std::vector<int16_t> scratchBuffer_;
    std::vector<int16_t> downsampledBuffer_;
    std::vector<int16_t> internalOutBuffer_;
};

} // namespace pitchsafe

#endif // PITCHSAFE_PROCESSOR_H
