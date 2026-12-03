#include "InterpolateShannon.h"

#include <cmath>

namespace soundtouch {

namespace {
constexpr double kPi = 3.14159265358979323846;

inline double sincWindow(double x) {
    if (std::fabs(x) < 1e-8) {
        return 1.0;
    }
    const double s = std::sin(kPi * x) / (kPi * x);
    const double w = 0.54 + 0.46 * std::cos(kPi * x / 4.0);
    return s * w;
}

inline SAMPLETYPE clampOut(double val) {
#ifdef SOUNDTOUCH_INTEGER_SAMPLES
    if (val > 32767.0) return 32767;
    if (val < -32768.0) return -32768;
    return static_cast<SAMPLETYPE>(std::llround(val));
#else
    return static_cast<SAMPLETYPE>(val);
#endif
}
} // namespace

InterpolateShannon::InterpolateShannon() {
    resetRegisters();
}

void InterpolateShannon::resetRegisters() {
    fract = 0.0;
}

int InterpolateShannon::transposeMono(SAMPLETYPE* dst, const SAMPLETYPE* src, int& srcSamples) {
    int i = 0;
    const int srcSampleEnd = srcSamples - 8;
    int srcCount = 0;

    while (srcCount < srcSampleEnd) {
        double out = 0.0;
        for (int k = 0; k < 8; ++k) {
            out += src[k] * sincWindow((k - 3) - fract);
        }
        dst[i++] = clampOut(out);

        fract += rate;
        const int whole = static_cast<int>(fract);
        fract -= whole;
        srcCount += whole;
        src += whole;
    }

    srcSamples = srcCount;
    return i;
}

int InterpolateShannon::transposeStereo(SAMPLETYPE* dst, const SAMPLETYPE* src, int& srcSamples) {
    int i = 0;
    const int srcSampleEnd = srcSamples - 8;
    int srcCount = 0;

    while (srcCount < srcSampleEnd) {
        double outL = 0.0;
        double outR = 0.0;
        for (int k = 0; k < 8; ++k) {
            const double w = sincWindow((k - 3) - fract);
            outL += src[k * 2] * w;
            outR += src[k * 2 + 1] * w;
        }
        dst[i * 2] = clampOut(outL);
        dst[i * 2 + 1] = clampOut(outR);
        ++i;

        fract += rate;
        const int whole = static_cast<int>(fract);
        fract -= whole;
        srcCount += whole;
        src += whole * 2;
    }

    srcSamples = srcCount;
    return i;
}

int InterpolateShannon::transposeMulti(SAMPLETYPE* dst, const SAMPLETYPE* src, int& srcSamples) {
    int i = 0;
    const int srcSampleEnd = srcSamples - 8;
    int srcCount = 0;

    while (srcCount < srcSampleEnd) {
        double weights[8];
        for (int k = 0; k < 8; ++k) {
            weights[k] = sincWindow((k - 3) - fract);
        }
        for (int ch = 0; ch < numChannels; ++ch) {
            double out = 0.0;
            for (int k = 0; k < 8; ++k) {
                out += src[k * numChannels + ch] * weights[k];
            }
            dst[i * numChannels + ch] = clampOut(out);
        }
        ++i;

        fract += rate;
        const int whole = static_cast<int>(fract);
        fract -= whole;
        srcCount += whole;
        src += whole * numChannels;
    }

    srcSamples = srcCount;
    return i;
}

} // namespace soundtouch
