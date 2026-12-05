#ifndef PITCHSAFE_PROCESSOR_H
#define PITCHSAFE_PROCESSOR_H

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

    std::vector<int16_t> scratchBuffer_;
};

} // namespace pitchsafe

#endif // PITCHSAFE_PROCESSOR_H
