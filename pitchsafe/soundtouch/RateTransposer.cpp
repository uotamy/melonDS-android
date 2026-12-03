#include "RateTransposer.h"
#include "InterpolateCubic.h"
#include "InterpolateLinear.h"
#include "InterpolateShannon.h"

#include <algorithm>
#include <cassert>

namespace soundtouch {

TransposerBase* TransposerBase::newInstance(Algorithm algorithm) {
    switch (algorithm) {
        case LINEAR:
#ifdef SOUNDTOUCH_INTEGER_SAMPLES
            return new InterpolateLinearInteger();
#else
            return new InterpolateLinearFloat();
#endif
        case CUBIC:
            return new InterpolateCubic();
        case SHANNON:
            return new InterpolateShannon();
        default:
#ifdef SOUNDTOUCH_INTEGER_SAMPLES
            return new InterpolateLinearInteger();
#else
            return new InterpolateLinearFloat();
#endif
    }
}

int TransposerBase::transpose(FIFOSampleBuffer& dest, FIFOSampleBuffer& src) {
    int numSrcSamples = static_cast<int>(src.numSamples());
    if (numSrcSamples <= 0) {
        return 0;
    }

    const int maxOutput = static_cast<int>(static_cast<double>(numSrcSamples) / std::max(0.05, rate)) + 16;
    SAMPLETYPE* pDest = dest.ptrEnd(static_cast<uint>(maxOutput));
    const SAMPLETYPE* pSrc = src.ptrBegin();

    int numOutput = 0;
    if (numChannels == 1) {
        numOutput = transposeMono(pDest, pSrc, numSrcSamples);
    } else if (numChannels == 2) {
        numOutput = transposeStereo(pDest, pSrc, numSrcSamples);
    } else {
        numOutput = transposeMulti(pDest, pSrc, numSrcSamples);
    }

    dest.putSamples(static_cast<uint>(numOutput));
    src.receiveSamples(static_cast<uint>(numSrcSamples));
    return numOutput;
}

RateTransposer::RateTransposer()
    : FIFOProcessor(&outputBuffer) {
#ifdef SOUNDTOUCH_INTEGER_SAMPLES
    pTransposer = TransposerBase::newInstance(TransposerBase::LINEAR);
#else
    pTransposer = TransposerBase::newInstance(TransposerBase::CUBIC);
#endif
    pAAFilter = new AAFilter(64);
    setChannels(2);
    setRate(1.0);
}

RateTransposer::~RateTransposer() {
    delete pAAFilter;
    delete pTransposer;
}

RateTransposer* RateTransposer::newInstance() {
    return new RateTransposer();
}

void RateTransposer::setChannels(int channels) {
    assert(channels > 0);
    if (pTransposer != nullptr) {
        pTransposer->setChannels(channels);
    }
    inputBuffer.setChannels(channels);
    midBuffer.setChannels(channels);
    outputBuffer.setChannels(channels);
}

void RateTransposer::setRate(double newRate) {
    uRate = newRate;
    double fCutoff = 0.5;
    if (newRate > 1.0) {
        fCutoff = 0.5 / newRate;
    } else if (newRate < 1.0) {
        fCutoff = 0.5 * newRate;
    }
    if (pAAFilter != nullptr) {
        pAAFilter->setCutoffFreq(fCutoff);
    }
    if (pTransposer != nullptr) {
        pTransposer->setRate(newRate);
    }
}

int RateTransposer::getLatency() const {
    int lat = pTransposer ? pTransposer->getLatency() : 0;
    if (bUseAAFilter && pAAFilter != nullptr) {
        lat += static_cast<int>(pAAFilter->getLength() / 2);
    }
    return lat;
}

int RateTransposer::isEmpty() const {
    return (outputBuffer.isEmpty() && inputBuffer.isEmpty() && midBuffer.isEmpty()) ? 1 : 0;
}

void RateTransposer::clear() {
    outputBuffer.clear();
    midBuffer.clear();
    inputBuffer.clear();
    if (pTransposer != nullptr) {
        pTransposer->resetRegisters();
    }
}

void RateTransposer::putSamples(const SAMPLETYPE* samples, uint numSamples) {
    processSamples(samples, numSamples);
}

void RateTransposer::processSamples(const SAMPLETYPE* src, uint numSamples) {
    if (numSamples == 0) {
        return;
    }

    inputBuffer.putSamples(src, numSamples);

    if (!bUseAAFilter) {
        pTransposer->transpose(outputBuffer, inputBuffer);
        return;
    }

    if (uRate < 1.0) {
        // Upsampling: transpose first, then anti-alias filter
        pTransposer->transpose(midBuffer, inputBuffer);
        pAAFilter->evaluate(outputBuffer, midBuffer);
    } else {
        // Downsampling: anti-alias filter first, then transpose
        pAAFilter->evaluate(midBuffer, inputBuffer);
        pTransposer->transpose(outputBuffer, midBuffer);
    }
}

} // namespace soundtouch
