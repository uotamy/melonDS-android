#include "AAFilter.h"
#include "FIRFilter.h"

#include <algorithm>
#include <cassert>
#include <cmath>
#include <vector>

namespace soundtouch {

namespace {
constexpr double kPi = 3.14159265358979323846;
} // namespace

AAFilter::AAFilter(uint newLength) {
    pFIR = FIRFilter::newInstance();
    setLength(newLength);
}

AAFilter::~AAFilter() {
    delete pFIR;
}

void AAFilter::setCutoffFreq(double newCutoffFreq) {
    cutoffFreq = std::clamp(newCutoffFreq, 0.01, 0.5);
    calculateCoeffs();
}

void AAFilter::setLength(uint newLength) {
    length = std::max<uint>(8u, (newLength / 8u) * 8u);
    calculateCoeffs();
}

uint AAFilter::getLength() const {
    return pFIR->getLength();
}

void AAFilter::calculateCoeffs() {
    assert(length >= 8);
    std::vector<double> work(length);
    double sum = 0.0;
    const double center = 0.5 * static_cast<double>(length - 1);
    const double wc = 2.0 * kPi * cutoffFreq;

    for (uint i = 0; i < length; ++i) {
        const double x = static_cast<double>(i) - center;
        double sincVal;
        if (std::fabs(x) < 1e-9) {
            sincVal = 2.0 * cutoffFreq;
        } else {
            sincVal = std::sin(wc * x) / (kPi * x);
        }
        const double window = 0.54 - 0.46 * std::cos((2.0 * kPi * static_cast<double>(i)) / static_cast<double>(length - 1));
        work[i] = sincVal * window;
        sum += work[i];
    }

    if (std::fabs(sum) < 1e-12) {
        sum = 1.0;
    }

    std::vector<SAMPLETYPE> coeffs(length);
#ifdef SOUNDTOUCH_INTEGER_SAMPLES
    constexpr uint divFactor = 15;
    constexpr double scale = static_cast<double>(1 << divFactor);
    for (uint i = 0; i < length; ++i) {
        coeffs[i] = static_cast<SAMPLETYPE>(std::llround((work[i] / sum) * scale));
    }
    pFIR->setCoefficients(coeffs.data(), length, divFactor);
#else
    for (uint i = 0; i < length; ++i) {
        coeffs[i] = static_cast<SAMPLETYPE>(work[i] / sum);
    }
    pFIR->setCoefficients(coeffs.data(), length, 0);
#endif
}

uint AAFilter::evaluate(SAMPLETYPE* dest, const SAMPLETYPE* src, uint numSamples, uint numChannels) const {
    return pFIR->evaluate(dest, src, numSamples, numChannels);
}

uint AAFilter::evaluate(FIFOSampleBuffer& dest, FIFOSampleBuffer& src) const {
    const uint numSrcSamples = src.numSamples();
    if (numSrcSamples <= length) {
        return 0;
    }

    const uint numChannels = static_cast<uint>(src.getChannels());
    assert(numChannels == static_cast<uint>(dest.getChannels()));

    SAMPLETYPE* pDest = dest.ptrEnd(numSrcSamples);
    const SAMPLETYPE* pSrc = src.ptrBegin();
    const uint result = pFIR->evaluate(pDest, pSrc, numSrcSamples, numChannels);
    dest.putSamples(result);
    src.receiveSamples(result);
    return result;
}

} // namespace soundtouch
