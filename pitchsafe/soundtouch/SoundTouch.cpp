#include "SoundTouch.h"
#include "RateTransposer.h"
#include "TDStretch.h"

#include <algorithm>
#include <cassert>
#include <cmath>
#include <vector>

namespace soundtouch {

SoundTouch::SoundTouch() {
    pRateTransposer = RateTransposer::newInstance();
    pTDStretch = TDStretch::newInstance();

    setOutPipe(pTDStretch);

    virtualRate = 1.0;
    virtualTempo = 1.0;
    virtualPitch = 1.0;
    channels = 0;
    bSrateSet = false;
    samplesExpectedOut = 0;
    samplesOutput = 0;

    calcEffectiveRateAndTempo();
}

SoundTouch::~SoundTouch() {
    delete pRateTransposer;
    delete pTDStretch;
}

const char* SoundTouch::getVersionString() {
    return SOUNDTOUCH_VERSION;
}

uint SoundTouch::getVersionId() {
    return SOUNDTOUCH_VERSION_ID;
}

void SoundTouch::setChannels(uint numChannels) {
    if (numChannels == 0 || numChannels > 8) {
        ST_THROW_RT_ERROR("Illegal number of channels");
    }
    channels = numChannels;
    pRateTransposer->setChannels(static_cast<int>(numChannels));
    pTDStretch->setChannels(static_cast<int>(numChannels));
}

void SoundTouch::setRate(double newRate) {
    virtualRate = std::max(0.01, newRate);
    calcEffectiveRateAndTempo();
}

void SoundTouch::setRateChange(double newRate) {
    setRate(1.0 + 0.01 * newRate);
}

void SoundTouch::setTempo(double newTempo) {
    virtualTempo = std::max(0.01, newTempo);
    calcEffectiveRateAndTempo();
}

void SoundTouch::setTempoChange(double newTempo) {
    setTempo(1.0 + 0.01 * newTempo);
}

void SoundTouch::setPitch(double newPitch) {
    virtualPitch = std::max(0.01, newPitch);
    calcEffectiveRateAndTempo();
}

void SoundTouch::setPitchOctaves(double newPitch) {
    setPitch(std::exp(0.69314718056 * newPitch));
}

void SoundTouch::setPitchSemiTones(int newSemiTones) {
    setPitchSemiTones(static_cast<double>(newSemiTones));
}

void SoundTouch::setPitchSemiTones(double newSemiTones) {
    setPitchOctaves(newSemiTones / 12.0);
}

void SoundTouch::calcEffectiveRateAndTempo() {
    const double oldTempo = tempo;
    const double oldRate = rate;

    tempo = virtualTempo / virtualPitch;
    rate = virtualPitch * virtualRate;

    if (std::fabs(rate - oldRate) > 1e-9) {
        pRateTransposer->setRate(rate);
    }
    if (std::fabs(tempo - oldTempo) > 1e-9) {
        pTDStretch->setTempo(tempo);
    }

    if (rate > 1.00001) {
        if (output != pRateTransposer) {
            output = pRateTransposer;
        }
    } else if (rate < 0.99999) {
        if (output != pTDStretch) {
            output = pTDStretch;
        }
    } else {
        output = pTDStretch;
    }
}

void SoundTouch::setSampleRate(uint srate) {
    bSrateSet = true;
    pTDStretch->setParameters(static_cast<int>(srate));
}

double SoundTouch::getInputOutputSampleRatio() const {
    return 1.0 / (tempo * rate);
}

void SoundTouch::putSamples(const SAMPLETYPE* samples, uint numSamples) {
    if (!bSrateSet) {
        ST_THROW_RT_ERROR("SoundTouch : Sample rate not defined");
    }
    if (channels == 0) {
        ST_THROW_RT_ERROR("SoundTouch : Number of channels not defined");
    }

    samplesExpectedOut += static_cast<uint>(static_cast<double>(numSamples) / (tempo * rate) + 0.5);

    if (rate > 1.00001) {
        // Stretch tempo first, then transpose rate down/up
        pTDStretch->putSamples(samples, numSamples);
        pRateTransposer->moveSamples(*pTDStretch);
    } else if (rate < 0.99999) {
        // Transpose rate first, then stretch tempo
        pRateTransposer->putSamples(samples, numSamples);
        pTDStretch->moveSamples(*pRateTransposer);
    } else {
        // Pitch unchanged: bypass RateTransposer completely
        pTDStretch->putSamples(samples, numSamples);
    }
}

uint SoundTouch::receiveSamples(SAMPLETYPE* outBuffer, uint maxSamples) {
    const uint ret = FIFOProcessor::receiveSamples(outBuffer, maxSamples);
    samplesOutput += static_cast<long>(ret);
    return ret;
}

uint SoundTouch::receiveSamples(uint maxSamples) {
    const uint ret = FIFOProcessor::receiveSamples(maxSamples);
    samplesOutput += static_cast<long>(ret);
    return ret;
}

void SoundTouch::flush() {
    if (!bSrateSet || channels == 0) {
        return;
    }

    constexpr uint kSilenceBatch = 64;
    std::vector<SAMPLETYPE> buff(kSilenceBatch * channels, 0);

    const uint targetOut = samplesExpectedOut;
    uint fed = 0;
    const uint maxPad = std::max<uint>(4096u, static_cast<uint>(pTDStretch->getLatency()) * 2u);

    while ((static_cast<long>(output->numSamples()) + samplesOutput) < static_cast<long>(targetOut) && fed < maxPad) {
        putSamples(buff.data(), kSilenceBatch);
        fed += kSilenceBatch;
    }

    const long remainingNeeded = static_cast<long>(targetOut) - samplesOutput;
    if (remainingNeeded > 0 && output->numSamples() > static_cast<uint>(remainingNeeded)) {
        output->adjustAmountOfSamples(static_cast<uint>(remainingNeeded));
    }

    pRateTransposer->clear();
    pTDStretch->clearInput();
    samplesExpectedOut = 0;
    samplesOutput = 0;
}

void SoundTouch::clear() {
    samplesExpectedOut = 0;
    samplesOutput = 0;
    pRateTransposer->clear();
    pTDStretch->clear();
}

bool SoundTouch::setSetting(int settingId, int value) {
    int sampleRate, sequenceMs, seekWindowMs, overlapMs;
    pTDStretch->getParameters(&sampleRate, &sequenceMs, &seekWindowMs, &overlapMs);

    switch (settingId) {
        case SETTING_USE_AA_FILTER:
            pRateTransposer->enableAAFilter(value != 0);
            return true;
        case SETTING_USE_QUICKSEEK:
            pTDStretch->enableQuickSeek(value != 0);
            return true;
        case SETTING_SEQUENCE_MS:
            pTDStretch->setParameters(sampleRate, value, seekWindowMs, overlapMs);
            return true;
        case SETTING_SEEKWINDOW_MS:
            pTDStretch->setParameters(sampleRate, sequenceMs, value, overlapMs);
            return true;
        case SETTING_OVERLAP_MS:
            pTDStretch->setParameters(sampleRate, sequenceMs, seekWindowMs, value);
            return true;
        default:
            return false;
    }
}

int SoundTouch::getSetting(int settingId) const {
    int sampleRate, sequenceMs, seekWindowMs, overlapMs;
    pTDStretch->getParameters(&sampleRate, &sequenceMs, &seekWindowMs, &overlapMs);

    switch (settingId) {
        case SETTING_USE_AA_FILTER:
            return pRateTransposer->isAAFilterEnabled() ? 1 : 0;
        case SETTING_USE_QUICKSEEK:
            return pTDStretch->isQuickSeekEnabled() ? 1 : 0;
        case SETTING_SEQUENCE_MS:
            return sequenceMs;
        case SETTING_SEEKWINDOW_MS:
            return seekWindowMs;
        case SETTING_OVERLAP_MS:
            return overlapMs;
        case SETTING_NOMINAL_INPUT_SEQUENCE:
            return pTDStretch->getInputSampleReq();
        case SETTING_NOMINAL_OUTPUT_SEQUENCE:
            return pTDStretch->getOutputBatchSize();
        case SETTING_INITIAL_LATENCY:
            return pTDStretch->getLatency() + (pRateTransposer ? pRateTransposer->getLatency() : 0);
        default:
            return 0;
    }
}

uint SoundTouch::numUnprocessedSamples() const {
    if (pTDStretch != nullptr) {
        const FIFOSamplePipe* psp = pTDStretch->getInput();
        if (psp != nullptr) {
            return psp->numSamples();
        }
    }
    return 0;
}

} // namespace soundtouch
