#ifndef FIFOSamplePipe_H
#define FIFOSamplePipe_H

#include "STTypes.h"
#include <cassert>

namespace soundtouch {

class FIFOSamplePipe {
public:
    virtual ~FIFOSamplePipe() = default;

    virtual SAMPLETYPE* ptrBegin() = 0;
    virtual void putSamples(const SAMPLETYPE* samples, uint numSamples) = 0;

    virtual void moveSamples(FIFOSamplePipe& other) {
        int oNumSamples = static_cast<int>(other.numSamples());
        putSamples(other.ptrBegin(), static_cast<uint>(oNumSamples));
        other.receiveSamples(static_cast<uint>(oNumSamples));
    }

    virtual uint receiveSamples(SAMPLETYPE* output, uint maxSamples) = 0;
    virtual uint receiveSamples(uint maxSamples) = 0;
    virtual uint numSamples() const = 0;
    virtual int isEmpty() const = 0;
    virtual void clear() = 0;
    virtual uint adjustAmountOfSamples(uint numSamples) = 0;
};

class FIFOProcessor : public FIFOSamplePipe {
protected:
    FIFOSamplePipe* output = nullptr;

    void setOutPipe(FIFOSamplePipe* pOutput) {
        assert(output == nullptr);
        assert(pOutput != nullptr);
        output = pOutput;
    }

    FIFOProcessor() = default;
    explicit FIFOProcessor(FIFOSamplePipe* pOutput) : output(pOutput) {}

public:
    SAMPLETYPE* ptrBegin() override {
        return output->ptrBegin();
    }

    uint receiveSamples(SAMPLETYPE* outBuffer, uint maxSamples) override {
        return output->receiveSamples(outBuffer, maxSamples);
    }

    uint receiveSamples(uint maxSamples) override {
        return output->receiveSamples(maxSamples);
    }

    uint numSamples() const override {
        return output->numSamples();
    }

    int isEmpty() const override {
        return output->isEmpty();
    }

    uint adjustAmountOfSamples(uint numSamples) override {
        return output->adjustAmountOfSamples(numSamples);
    }
};

} // namespace soundtouch

#endif // FIFOSamplePipe_H
