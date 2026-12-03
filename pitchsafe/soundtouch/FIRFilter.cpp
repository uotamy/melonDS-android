#include "FIRFilter.h"

#include <algorithm>
#include <cassert>
#include <cmath>
#include <cstdint>
#include <cstring>

namespace soundtouch {

namespace {
inline SAMPLETYPE clampSample(int64_t val) {
#ifdef SOUNDTOUCH_INTEGER_SAMPLES
    if (val > 32767) return 32767;
    if (val < -32768) return -32768;
    return static_cast<SAMPLETYPE>(val);
#else
    return static_cast<SAMPLETYPE>(val);
#endif
}
} // namespace

FIRFilter::~FIRFilter() {
    delete[] filterCoeffs;
    delete[] filterCoeffsStereo;
}

FIRFilter* FIRFilter::newInstance() {
    return new FIRFilter();
}

uint FIRFilter::getLength() const {
    return length;
}

void FIRFilter::setCoefficients(const SAMPLETYPE* coeffs, uint newLength, uint uResultDivFactor) {
    assert(newLength > 0);
    length = newLength;
    lengthDiv8 = length / 8;
    resultDivFactor = uResultDivFactor;
    resultDivider = static_cast<SAMPLETYPE>(1 << resultDivFactor);

    delete[] filterCoeffs;
    delete[] filterCoeffsStereo;

    filterCoeffs = new SAMPLETYPE[length];
    std::memcpy(filterCoeffs, coeffs, length * sizeof(SAMPLETYPE));

    filterCoeffsStereo = new SAMPLETYPE[length * 2];
    for (uint i = 0; i < length; ++i) {
        filterCoeffsStereo[i * 2] = coeffs[i];
        filterCoeffsStereo[i * 2 + 1] = coeffs[i];
    }
}

uint FIRFilter::evaluateFilterMono(SAMPLETYPE* dest, const SAMPLETYPE* src, uint numSamples) const {
    if (numSamples <= length) {
        return 0;
    }
    const uint end = numSamples - length;
    for (uint j = 0; j < end; ++j) {
        int64_t sum = 0;
        for (uint i = 0; i < length; ++i) {
            sum += static_cast<int64_t>(src[j + i]) * static_cast<int64_t>(filterCoeffs[i]);
        }
#ifdef SOUNDTOUCH_INTEGER_SAMPLES
        dest[j] = clampSample(sum >> resultDivFactor);
#else
        dest[j] = static_cast<SAMPLETYPE>(sum);
#endif
    }
    return end;
}

uint FIRFilter::evaluateFilterStereo(SAMPLETYPE* dest, const SAMPLETYPE* src, uint numSamples) const {
    if (numSamples <= length) {
        return 0;
    }
    const uint end = numSamples - length;
    for (uint j = 0; j < end; ++j) {
        int64_t sumL = 0;
        int64_t sumR = 0;
        const SAMPLETYPE* s = src + j * 2;
        for (uint i = 0; i < length; ++i) {
            const int64_t coeff = static_cast<int64_t>(filterCoeffs[i]);
            sumL += static_cast<int64_t>(s[i * 2]) * coeff;
            sumR += static_cast<int64_t>(s[i * 2 + 1]) * coeff;
        }
#ifdef SOUNDTOUCH_INTEGER_SAMPLES
        dest[j * 2] = clampSample(sumL >> resultDivFactor);
        dest[j * 2 + 1] = clampSample(sumR >> resultDivFactor);
#else
        dest[j * 2] = static_cast<SAMPLETYPE>(sumL);
        dest[j * 2 + 1] = static_cast<SAMPLETYPE>(sumR);
#endif
    }
    return end;
}

uint FIRFilter::evaluateFilterMulti(SAMPLETYPE* dest, const SAMPLETYPE* src, uint numSamples, uint numChannels) const {
    if (numSamples <= length) {
        return 0;
    }
    const uint end = numSamples - length;
    for (uint j = 0; j < end; ++j) {
        for (uint ch = 0; ch < numChannels; ++ch) {
            int64_t sum = 0;
            const SAMPLETYPE* s = src + j * numChannels + ch;
            for (uint i = 0; i < length; ++i) {
                sum += static_cast<int64_t>(s[i * numChannels]) * static_cast<int64_t>(filterCoeffs[i]);
            }
#ifdef SOUNDTOUCH_INTEGER_SAMPLES
            dest[j * numChannels + ch] = clampSample(sum >> resultDivFactor);
#else
            dest[j * numChannels + ch] = static_cast<SAMPLETYPE>(sum);
#endif
        }
    }
    return end;
}

uint FIRFilter::evaluate(SAMPLETYPE* dest, const SAMPLETYPE* src, uint numSamples, uint numChannels) const {
    assert(length > 0);
    if (numChannels == 1) {
        return evaluateFilterMono(dest, src, numSamples);
    }
    if (numChannels == 2) {
        return evaluateFilterStereo(dest, src, numSamples);
    }
    return evaluateFilterMulti(dest, src, numSamples, numChannels);
}

} // namespace soundtouch
