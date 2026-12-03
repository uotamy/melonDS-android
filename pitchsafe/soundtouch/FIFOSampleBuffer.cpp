#include "FIFOSampleBuffer.h"

#include <algorithm>
#include <cassert>
#include <cstdlib>
#include <cstring>

namespace soundtouch {

FIFOSampleBuffer::FIFOSampleBuffer(int numChannels) {
    assert(numChannels > 0);
    channels = static_cast<uint>(numChannels);
}

FIFOSampleBuffer::~FIFOSampleBuffer() {
    delete[] bufferUnaligned;
    bufferUnaligned = nullptr;
    buffer = nullptr;
}

void FIFOSampleBuffer::setChannels(int numChannels) {
    assert(numChannels > 0);
    const uint usedBytes = samplesInBuffer * channels * sizeof(SAMPLETYPE);
    channels = static_cast<uint>(numChannels);
    if (usedBytes > 0 && channels > 0) {
        samplesInBuffer = usedBytes / (channels * sizeof(SAMPLETYPE));
    } else {
        samplesInBuffer = 0;
    }
    bufferPos = 0;
}

int FIFOSampleBuffer::getChannels() const {
    return static_cast<int>(channels);
}

void FIFOSampleBuffer::rewind() {
    if (buffer != nullptr && bufferPos > 0) {
        if (samplesInBuffer > 0) {
            std::memmove(
                buffer,
                ptrBegin(),
                static_cast<size_t>(samplesInBuffer) * channels * sizeof(SAMPLETYPE)
            );
        }
        bufferPos = 0;
    }
}

uint FIFOSampleBuffer::getCapacity() const {
    return sizeInBytes / (channels * sizeof(SAMPLETYPE));
}

void FIFOSampleBuffer::ensureCapacity(uint capacityRequirement) {
    if (capacityRequirement > getCapacity()) {
        const uint newBytes = (capacityRequirement * channels * sizeof(SAMPLETYPE) + 4095u) & ~4095u;
        const uint allocSamples = (newBytes / sizeof(SAMPLETYPE)) + 16u;
        SAMPLETYPE* tempUnaligned = new SAMPLETYPE[allocSamples];
        SAMPLETYPE* temp = reinterpret_cast<SAMPLETYPE*>(SOUNDTOUCH_ALIGN_POINTER_16(tempUnaligned));

        if (samplesInBuffer > 0 && buffer != nullptr) {
            std::memcpy(
                temp,
                ptrBegin(),
                static_cast<size_t>(samplesInBuffer) * channels * sizeof(SAMPLETYPE)
            );
        }

        delete[] bufferUnaligned;
        bufferUnaligned = tempUnaligned;
        buffer = temp;
        sizeInBytes = newBytes;
        bufferPos = 0;
    } else {
        const uint capacity = getCapacity();
        if (bufferPos + capacityRequirement > capacity) {
            rewind();
        }
    }
}

SAMPLETYPE* FIFOSampleBuffer::ptrBegin() {
    if (buffer == nullptr) {
        return nullptr;
    }
    return buffer + static_cast<size_t>(bufferPos) * channels;
}

SAMPLETYPE* FIFOSampleBuffer::ptrEnd(uint slackCapacity) {
    ensureCapacity(samplesInBuffer + slackCapacity);
    return buffer + static_cast<size_t>(bufferPos + samplesInBuffer) * channels;
}

void FIFOSampleBuffer::putSamples(const SAMPLETYPE* samples, uint numSamples) {
    if (numSamples == 0) {
        return;
    }
    SAMPLETYPE* dst = ptrEnd(numSamples);
    std::memcpy(dst, samples, static_cast<size_t>(numSamples) * channels * sizeof(SAMPLETYPE));
    samplesInBuffer += numSamples;
}

void FIFOSampleBuffer::putSamples(uint numSamples) {
    if (numSamples == 0) {
        return;
    }
    ensureCapacity(samplesInBuffer + numSamples);
    samplesInBuffer += numSamples;
}

uint FIFOSampleBuffer::receiveSamples(SAMPLETYPE* output, uint maxSamples) {
    const uint num = std::min(maxSamples, samplesInBuffer);
    if (num > 0 && output != nullptr) {
        std::memcpy(output, ptrBegin(), static_cast<size_t>(num) * channels * sizeof(SAMPLETYPE));
    }
    return receiveSamples(num);
}

uint FIFOSampleBuffer::receiveSamples(uint maxSamples) {
    const uint num = std::min(maxSamples, samplesInBuffer);
    samplesInBuffer -= num;
    if (samplesInBuffer == 0) {
        bufferPos = 0;
    } else {
        bufferPos += num;
    }
    return num;
}

uint FIFOSampleBuffer::numSamples() const {
    return samplesInBuffer;
}

int FIFOSampleBuffer::isEmpty() const {
    return samplesInBuffer == 0 ? 1 : 0;
}

void FIFOSampleBuffer::clear() {
    samplesInBuffer = 0;
    bufferPos = 0;
}

uint FIFOSampleBuffer::adjustAmountOfSamples(uint numSamples) {
    if (numSamples < samplesInBuffer) {
        samplesInBuffer = numSamples;
    }
    return samplesInBuffer;
}

void FIFOSampleBuffer::addSilent(uint nSamples) {
    if (nSamples == 0) {
        return;
    }
    SAMPLETYPE* dst = ptrEnd(nSamples);
    std::memset(dst, 0, static_cast<size_t>(nSamples) * channels * sizeof(SAMPLETYPE));
    samplesInBuffer += nSamples;
}

} // namespace soundtouch
