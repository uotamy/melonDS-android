#include "TDStretch.h"
#include "cpu_detect.h"

#include <algorithm>
#include <cassert>
#include <cmath>
#include <cstring>

namespace soundtouch {

namespace {
constexpr int kMaxChannels = 8;
} // namespace

TDStretch::TDStretch()
    : FIFOProcessor(&outputBuffer),
      outputBuffer(2),
      inputBuffer(2) {
    detectCPUextensions();
    setParameters(44100, DEFAULT_SEQUENCE_MS, DEFAULT_SEEKWINDOW_MS, DEFAULT_OVERLAP_MS);
    setTempo(1.0);
    clear();
}

TDStretch::~TDStretch() {
    delete[] pMidBufferUnaligned;
    pMidBufferUnaligned = nullptr;
    pMidBuffer = nullptr;
}

TDStretch* TDStretch::newInstance() {
    return new TDStretch();
}

void TDStretch::setParameters(int aSampleRate, int aSequenceMS, int aSeekWindowMS, int aOverlapMS) {
    if (aSampleRate > 0) {
        sampleRate = aSampleRate;
    }
    if (aOverlapMS >= 0) {
        overlapMs = aOverlapMS;
    }
    if (aSequenceMS > 0) {
        sequenceMs = aSequenceMS;
        bAutoSeqSetting = false;
    } else if (aSequenceMS == 0) {
        bAutoSeqSetting = true;
    }
    if (aSeekWindowMS > 0) {
        seekWindowMs = aSeekWindowMS;
        bAutoSeekSetting = false;
    } else if (aSeekWindowMS == 0) {
        bAutoSeekSetting = true;
    }

    calcSeqParameters();
    calculateOverlapLength(overlapMs);
    setTempo(tempo);
}

void TDStretch::getParameters(int* pSampleRate, int* pSequenceMs, int* pSeekWindowMs, int* pOverlapMs) const {
    if (pSampleRate != nullptr) {
        *pSampleRate = sampleRate;
    }
    if (pSequenceMs != nullptr) {
        *pSequenceMs = bAutoSeqSetting ? DEFAULT_SEQUENCE_MS : sequenceMs;
    }
    if (pSeekWindowMs != nullptr) {
        *pSeekWindowMs = bAutoSeekSetting ? DEFAULT_SEEKWINDOW_MS : seekWindowMs;
    }
    if (pOverlapMs != nullptr) {
        *pOverlapMs = overlapMs;
    }
}

void TDStretch::calculateOverlapLength(int aOverlapMs) {
    int newOvl = (sampleRate * aOverlapMs) / 1000;
    if (newOvl < 16) {
        newOvl = 16;
    }
    newOvl -= newOvl % 8;
    acceptNewOverlapLength(newOvl);
}

void TDStretch::acceptNewOverlapLength(int newOverlapLength) {
    assert(newOverlapLength >= 8);
    if (newOverlapLength != overlapLength) {
        delete[] pMidBufferUnaligned;
        overlapLength = newOverlapLength;
        const size_t allocSamples = static_cast<size_t>(overlapLength) * kMaxChannels + 16;
        pMidBufferUnaligned = new SAMPLETYPE[allocSamples];
        pMidBuffer = reinterpret_cast<SAMPLETYPE*>(SOUNDTOUCH_ALIGN_POINTER_16(pMidBufferUnaligned));
        clearMidBuffer();
    }
    adaptNormal();
}

void TDStretch::adaptNormal() {
    slopingDivider = (overlapLength * overlapLength - 1) / 2;
    overlapDividerBitsPure = 0;
    overlapDividerBitsNorm = 0;
}

void TDStretch::calcSeqParameters() {
    if (bAutoSeqSetting) {
        double seq = 125.0 + (-50.0) * (tempo - 0.5);
        seq = std::clamp(seq, 50.0, 125.0);
        sequenceMs = static_cast<int>(seq + 0.5);
    }

    if (bAutoSeekSetting) {
        double seek = 25.0 + (-6.67) * (tempo - 0.5);
        seek = std::clamp(seek, 15.0, 25.0);
        seekWindowMs = static_cast<int>(seek + 0.5);
    }

    seekWindowLength = std::max(overlapLength + 8, (sampleRate * sequenceMs) / 1000);
    if (seekWindowLength < 2 * overlapLength) {
        seekWindowLength = 2 * overlapLength;
    }
    seekLength = std::max(1, (sampleRate * seekWindowMs) / 1000);
}

void TDStretch::setTempo(double newTempo) {
    tempo = std::clamp(newTempo, 0.05, 20.0);
    calcSeqParameters();

    nominalSkip = tempo * static_cast<double>(seekWindowLength - overlapLength);
    const int intskip = static_cast<int>(nominalSkip + 0.5);
    sampleReq = std::max(intskip + 1 + overlapLength, seekWindowLength) + seekLength;
}

void TDStretch::setChannels(int numChannels) {
    assert(numChannels > 0 && numChannels <= kMaxChannels);
    if (channels == numChannels) {
        return;
    }
    channels = numChannels;
    inputBuffer.setChannels(channels);
    outputBuffer.setChannels(channels);
    clear();
}

void TDStretch::enableQuickSeek(bool enable) {
    bQuickSeek = enable;
}

bool TDStretch::isQuickSeekEnabled() const {
    return bQuickSeek;
}

void TDStretch::clearMidBuffer() {
    if (pMidBuffer != nullptr) {
        std::memset(pMidBuffer, 0, static_cast<size_t>(overlapLength) * kMaxChannels * sizeof(SAMPLETYPE));
    }
}

void TDStretch::clearInput() {
    inputBuffer.clear();
    clearMidBuffer();
    skipFract = 0.0;
}

void TDStretch::clear() {
    outputBuffer.clear();
    clearInput();
    clearCrossCorrState();
}

void TDStretch::clearCrossCorrState() {
    maxnorm = 0;
    maxnormf = 1e8f;
}

void TDStretch::overlapMono(SAMPLETYPE* pOutput, const SAMPLETYPE* pInput) const {
    for (int i = 0; i < overlapLength; ++i) {
        const long m = static_cast<long>(overlapLength - i);
        const long sum = static_cast<long>(pMidBuffer[i]) * m + static_cast<long>(pInput[i]) * i;
        pOutput[i] = static_cast<SAMPLETYPE>(sum / overlapLength);
    }
}

void TDStretch::overlapStereo(SAMPLETYPE* pOutput, const SAMPLETYPE* pInput) const {
    for (int i = 0; i < overlapLength; ++i) {
        const long m = static_cast<long>(overlapLength - i);
        const int idx = i * 2;
        const long sumL = static_cast<long>(pMidBuffer[idx]) * m + static_cast<long>(pInput[idx]) * i;
        const long sumR = static_cast<long>(pMidBuffer[idx + 1]) * m + static_cast<long>(pInput[idx + 1]) * i;
        pOutput[idx] = static_cast<SAMPLETYPE>(sumL / overlapLength);
        pOutput[idx + 1] = static_cast<SAMPLETYPE>(sumR / overlapLength);
    }
}

void TDStretch::overlapMulti(SAMPLETYPE* pOutput, const SAMPLETYPE* pInput) const {
    for (int i = 0; i < overlapLength; ++i) {
        const long m = static_cast<long>(overlapLength - i);
        const int base = i * channels;
        for (int ch = 0; ch < channels; ++ch) {
            const long sum = static_cast<long>(pMidBuffer[base + ch]) * m + static_cast<long>(pInput[base + ch]) * i;
            pOutput[base + ch] = static_cast<SAMPLETYPE>(sum / overlapLength);
        }
    }
}

void TDStretch::overlap(SAMPLETYPE* pOutput, const SAMPLETYPE* pInput, uint ovlPos) const {
    const SAMPLETYPE* src = pInput + static_cast<size_t>(ovlPos) * channels;
    if (channels == 1) {
        overlapMono(pOutput, src);
    } else if (channels == 2) {
        overlapStereo(pOutput, src);
    } else {
        overlapMulti(pOutput, src);
    }
}

double TDStretch::calcCrossCorr(const SAMPLETYPE* mixingPos, const SAMPLETYPE* compare, double& norm) {
    int64_t corr = 0;
    int64_t lnorm = 0;
    const int step = channels * 2;
    const int totalSamples = overlapLength * channels;

    if (channels == 2) {
        for (int i = 0; i < totalSamples; i += 4) {
            const int32_t a0 = mixingPos[i];
            const int32_t b0 = compare[i];
            const int32_t a1 = mixingPos[i + 1];
            const int32_t b1 = compare[i + 1];
            corr += static_cast<int64_t>(a0) * b0 + static_cast<int64_t>(a1) * b1;
            lnorm += static_cast<int64_t>(a0) * a0 + static_cast<int64_t>(a1) * a1;
        }
    } else {
        for (int i = 0; i < totalSamples; i += step) {
            for (int ch = 0; ch < channels; ++ch) {
                const int32_t a = mixingPos[i + ch];
                const int32_t b = compare[i + ch];
                corr += static_cast<int64_t>(a) * b;
                lnorm += static_cast<int64_t>(a) * a;
            }
        }
    }

    if (lnorm <= 0) {
        norm = 1.0;
        return 0.0;
    }

    norm = static_cast<double>(lnorm);
    const double dcorr = static_cast<double>(corr);
    return (corr >= 0) ? ((dcorr * dcorr) / norm) : -((dcorr * dcorr) / norm);
}

double TDStretch::calcCrossCorrAccumulate(const SAMPLETYPE* mixingPos, const SAMPLETYPE* compare, double& norm) {
    return calcCrossCorr(mixingPos, compare, norm);
}

int TDStretch::seekBestOverlapPositionFull(const SAMPLETYPE* refPos) {
    int bestOffs = 0;
    double norm = 0.0;
    double bestCorr = calcCrossCorr(refPos, pMidBuffer, norm);

    for (int i = 1; i < seekLength; ++i) {
        const double corr = calcCrossCorrAccumulate(refPos + i * channels, pMidBuffer, norm);
        if (corr > bestCorr) {
            bestCorr = corr;
            bestOffs = i;
        }
    }
    return bestOffs;
}

int TDStretch::seekBestOverlapPositionQuick(const SAMPLETYPE* refPos) {
    int bestOffs = 0;
    double norm = 0.0;
    double bestCorr = calcCrossCorr(refPos, pMidBuffer, norm);

    // Stage 1: coarse scan step 16 frames
    for (int i = 16; i < seekLength; i += 16) {
        const double corr = calcCrossCorrAccumulate(refPos + i * channels, pMidBuffer, norm);
        if (corr > bestCorr) {
            bestCorr = corr;
            bestOffs = i;
        }
    }

    // Stage 2: medium scan step 4 around coarse best [-12 .. +12]
    const int medStart = std::max(0, bestOffs - 12);
    const int medEnd = std::min(seekLength - 1, bestOffs + 12);
    const int coarseBest = bestOffs;
    for (int i = medStart; i <= medEnd; i += 4) {
        if (i == coarseBest) {
            continue;
        }
        const double corr = calcCrossCorrAccumulate(refPos + i * channels, pMidBuffer, norm);
        if (corr > bestCorr) {
            bestCorr = corr;
            bestOffs = i;
        }
    }

    // Stage 3: fine scan step 1 around medium best [-3 .. +3]
    const int fineStart = std::max(0, bestOffs - 3);
    const int fineEnd = std::min(seekLength - 1, bestOffs + 3);
    const int medBest = bestOffs;
    for (int i = fineStart; i <= fineEnd; ++i) {
        if (i == medBest) {
            continue;
        }
        const double corr = calcCrossCorrAccumulate(refPos + i * channels, pMidBuffer, norm);
        if (corr > bestCorr) {
            bestCorr = corr;
            bestOffs = i;
        }
    }
    return bestOffs;
}

int TDStretch::seekBestOverlapPosition(const SAMPLETYPE* refPos) {
    if (bQuickSeek) {
        return seekBestOverlapPositionQuick(refPos);
    }
    return seekBestOverlapPositionFull(refPos);
}

void TDStretch::processSamples() {
    while (static_cast<int>(inputBuffer.numSamples()) >= sampleReq) {
        const SAMPLETYPE* pInput = inputBuffer.ptrBegin();
        const int offset = seekBestOverlapPosition(pInput);

        // Cross-fade overlap segment into output
        overlap(outputBuffer.ptrEnd(static_cast<uint>(overlapLength)), pInput, static_cast<uint>(offset));
        outputBuffer.putSamples(static_cast<uint>(overlapLength));

        // Copy untouched middle of sequence segment
        const int temp = seekWindowLength - 2 * overlapLength;
        if (temp > 0) {
            outputBuffer.putSamples(
                pInput + static_cast<size_t>(offset + overlapLength) * channels,
                static_cast<uint>(temp)
            );
        }

        // Copy trailing overlap segment into pMidBuffer for next hop
        assert(seekWindowLength >= overlapLength);
        const SAMPLETYPE* pNextMid = pInput + static_cast<size_t>(offset + seekWindowLength - overlapLength) * channels;
        std::memcpy(pMidBuffer, pNextMid, static_cast<size_t>(overlapLength) * channels * sizeof(SAMPLETYPE));

        skipFract += nominalSkip;
        const int ovlSkip = static_cast<int>(skipFract);
        skipFract -= static_cast<double>(ovlSkip);
        inputBuffer.receiveSamples(static_cast<uint>(ovlSkip));
    }
}

void TDStretch::putSamples(const SAMPLETYPE* samples, uint numSamples) {
    inputBuffer.putSamples(samples, numSamples);
    processSamples();
}

} // namespace soundtouch
