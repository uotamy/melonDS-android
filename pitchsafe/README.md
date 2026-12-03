# pitchsafe

Shared emulator-agnostic C++ library for pitch-preserving audio time-stretching using SoundTouch (LGPL-2.1).

## CMake Integration

```cmake
add_subdirectory(../pitchsafe ./pitchsafe)
target_link_libraries(your_target pitchsafe)
```

## API Overview

`pitchsafe::PitchSafeProcessor` operates strictly on sample rate, channel count, and `int16_t` interleaved PCM buffers:

- `init(sampleRate, channels, preset)`
- `setSpeed(speed, pitchLock)` (matches `nativeSetSpeed(speed: Float, pitchLock: Boolean)` semantics)
- `isStretchingEnabled()`
- `processPcm16(input, inputFrames, elapsedWallSec, bufferedOutputFrames, outSamples)`
- `flush(outSamples)` / `reset()`
