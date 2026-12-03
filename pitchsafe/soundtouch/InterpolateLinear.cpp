#include "InterpolateLinear.h"

#include <algorithm>
#include <cassert>

namespace soundtouch {

namespace {
constexpr int kScaleBits = 16;
constexpr int kScale = 1 << kScaleBits;
} // namespace

InterpolateLinearInteger::InterpolateLinearInteger() {
    resetRegisters();
    setRate(1.0);
}

void InterpolateLinearInteger::resetRegisters() {
    iFract = 0;
}

void InterpolateLinearInteger::setRate(double newRate) {
    rate = newRate;
    iRate = static_cast<int>(newRate * kScale + 0.5);
}

int InterpolateLinearInteger::transposeMono(SAMPLETYPE* dst, const SAMPLETYPE* src, int& srcSamples) {
    int i = 0;
    int srcSampleEnd = srcSamples - 1;
    int srcCount = 0;

    while (srcCount < srcSampleEnd) {
        const long temp0 = static_cast<long>(src[0]) * (kScale - iFract);
        const long temp1 = static_cast<long>(src[1]) * iFract;
        dst[i++] = static_cast<SAMPLETYPE>((temp0 + temp1) >> kScaleBits);

        iFract += iRate;
        const int whole = iFract >> kScaleBits;
        iFract -= whole << kScaleBits;
        srcCount += whole;
        src += whole;
    }

    srcSamples = srcCount;
    return i;
}

int InterpolateLinearInteger::transposeStereo(SAMPLETYPE* dst, const SAMPLETYPE* src, int& srcSamples) {
    int i = 0;
    int srcSampleEnd = srcSamples - 1;
    int srcCount = 0;

    while (srcCount < srcSampleEnd) {
        const int w0 = kScale - iFract;
        const int w1 = iFract;
        const long outL = static_cast<long>(src[0]) * w0 + static_cast<long>(src[2]) * w1;
        const long outR = static_cast<long>(src[1]) * w0 + static_cast<long>(src[3]) * w1;
        dst[i * 2] = static_cast<SAMPLETYPE>(outL >> kScaleBits);
        dst[i * 2 + 1] = static_cast<SAMPLETYPE>(outR >> kScaleBits);
        ++i;

        iFract += iRate;
        const int whole = iFract >> kScaleBits;
        iFract -= whole << kScaleBits;
        srcCount += whole;
        src += whole * 2;
    }

    srcSamples = srcCount;
    return i;
}

int InterpolateLinearInteger::transposeMulti(SAMPLETYPE* dst, const SAMPLETYPE* src, int& srcSamples) {
    int i = 0;
    int srcSampleEnd = srcSamples - 1;
    int srcCount = 0;

    while (srcCount < srcSampleEnd) {
        const int w0 = kScale - iFract;
        const int w1 = iFract;
        for (int ch = 0; ch < numChannels; ++ch) {
            const long out = static_cast<long>(src[ch]) * w0 + static_cast<long>(src[ch + numChannels]) * w1;
            dst[i * numChannels + ch] = static_cast<SAMPLETYPE>(out >> kScaleBits);
        }
        ++i;

        iFract += iRate;
        const int whole = iFract >> kScaleBits;
        iFract -= whole << kScaleBits;
        srcCount += whole;
        src += whole * numChannels;
    }

    srcSamples = srcCount;
    return i;
}

InterpolateLinearFloat::InterpolateLinearFloat() {
    resetRegisters();
    setRate(1.0);
}

void InterpolateLinearFloat::resetRegisters() {
    fract = 0.0;
}

void InterpolateLinearFloat::setRate(double newRate) {
    rate = newRate;
}

int InterpolateLinearFloat::transposeMono(SAMPLETYPE* dst, const SAMPLETYPE* src, int& srcSamples) {
    int i = 0;
    int srcSampleEnd = srcSamples - 1;
    int srcCount = 0;

    while (srcCount < srcSampleEnd) {
        const double out = (1.0 - fract) * src[0] + fract * src[1];
        dst[i++] = static_cast<SAMPLETYPE>(out);

        fract += rate;
        const int whole = static_cast<int>(fract);
        fract -= whole;
        srcCount += whole;
        src += whole;
    }

    srcSamples = srcCount;
    return i;
}

int InterpolateLinearFloat::transposeStereo(SAMPLETYPE* dst, const SAMPLETYPE* src, int& srcSamples) {
    int i = 0;
    int srcSampleEnd = srcSamples - 1;
    int srcCount = 0;

    while (srcCount < srcSampleEnd) {
        const double outL = (1.0 - fract) * src[0] + fract * src[2];
        const double outR = (1.0 - fract) * src[1] + fract * src[3];
        dst[i * 2] = static_cast<SAMPLETYPE>(outL);
        dst[i * 2 + 1] = static_cast<SAMPLETYPE>(outR);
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

int InterpolateLinearFloat::transposeMulti(SAMPLETYPE* dst, const SAMPLETYPE* src, int& srcSamples) {
    int i = 0;
    int srcSampleEnd = srcSamples - 1;
    int srcCount = 0;

    while (srcCount < srcSampleEnd) {
        for (int ch = 0; ch < numChannels; ++ch) {
            const double out = (1.0 - fract) * src[ch] + fract * src[ch + numChannels];
            dst[i * numChannels + ch] = static_cast<SAMPLETYPE>(out);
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
