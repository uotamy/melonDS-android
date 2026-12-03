#ifndef FIFOSampleBuffer_H
#define FIFOSampleBuffer_H

#include "FIFOSamplePipe.h"

namespace soundtouch {

class FIFOSampleBuffer : public FIFOSamplePipe {
private:
    SAMPLETYPE* buffer = nullptr;
    SAMPLETYPE* bufferUnaligned = nullptr;
    uint sizeInBytes = 0;
    uint bufferPos = 0;
    uint samplesInBuffer = 0;
    uint channels = 2;

    void rewind();
    void ensureCapacity(uint capacityRequirement);
    uint getCapacity() const;

public:
    explicit FIFOSampleBuffer(int numChannels = 2);
    ~FIFOSampleBuffer() override;

    SAMPLETYPE* ptrBegin() override;
    SAMPLETYPE* ptrEnd(uint slackCapacity);

    void putSamples(const SAMPLETYPE* samples, uint numSamples) override;
    void putSamples(uint numSamples);

    uint receiveSamples(SAMPLETYPE* output, uint maxSamples) override;
    uint receiveSamples(uint maxSamples) override;

    uint numSamples() const override;
    void setChannels(int numChannels);
    int getChannels() const;
    int isEmpty() const override;
    void clear() override;
    uint adjustAmountOfSamples(uint numSamples) override;
    void addSilent(uint nSamples);
};

} // namespace soundtouch

#endif // FIFOSampleBuffer_H
