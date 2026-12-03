#include "InterpolateCubic.h"

#include <algorithm>
#include <cmath>

namespace soundtouch {

namespace {
inline SAMPLETYPE clampOut(double val) {
#ifdef SOUNDTOUCH_INTEGER_SAMPLES
    if (val > 32767.0) return 32767;
    if (val < -32768.0) return -32768;
    return static_cast<SAMPLETYPE>(std::llround(val));
#else
    return static_cast<SAMPLETYPE>(val);
#endif
}

inline double cubicCoeff(double y0, double y1, double y2, double y3, double x) {
    const double a = -0.5 * y0 + 1.5 * y1 - 1.5 * y2 + 0.5 * y3;
    const double b = y0 - 2.5 * y1 + 2.0 * y2 - 0.5 * y3;
    const double c = -0.5 * y0 + 0.5 * y2;
    const double d = y1;
    return ((a * x + b) * x + c) * x + d;
}
} // namespace

InterpolateCubic::InterpolateCubic() {
    resetRegisters();
}

void InterpolateCubic::resetRegisters() {
    fract = 0.0;
}

int InterpolateCubic::transposeMono(SAMPLETYPE* dst, const SAMPLETYPE* src, int& srcSamples) {
    int i = 0;
    const int srcSampleEnd = srcSamples - 4;
    int srcCount = 0;

    while (srcCount < srcSampleEnd) {
        const double out = cubicCoeff(src[0], src[1], src[2], src[3], fract);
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

int InterpolateCubic::transposeStereo(SAMPLETYPE* dst, const SAMPLETYPE* src, int& srcSamples) {
    int i = 0;
    const int srcSampleEnd = srcSamples - 4;
    int srcCount = 0;

    while (srcCount < srcSampleEnd) {
        const double outL = cubicCoeff(src[0], src[2], src[4], src[6], fract);
        const double outR = cubicCoeff(src[1], src[3], src[5], src[7], fract);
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

int InterpolateCubic::transposeMulti(SAMPLETYPE* dst, const SAMPLETYPE* src, int& srcSamples) {
    int i = 0;
    const int srcSampleEnd = srcSamples - 4;
    int srcCount = 0;

    while (srcCount < srcSampleEnd) {
        for (int ch = 0; ch < numChannels; ++ch) {
            const double out = cubicCoeff(
                src[ch],
                src[ch + numChannels],
                src[ch + numChannels * 2],
                src[ch + numChannels * 3],
                fract
            );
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
