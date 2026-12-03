#ifndef RateTransposer_H
#define RateTransposer_H

#include "AAFilter.h"
#include "FIFOSampleBuffer.h"
#include "FIFOSamplePipe.h"
#include "STTypes.h"

namespace soundtouch {

class TransposerBase {
public:
    enum Algorithm {
        LINEAR = 0,
        CUBIC,
        SHANNON
    };

protected:
    int numChannels = 1;
    double rate = 1.0;

    virtual int transposeMono(SAMPLETYPE* dst, const SAMPLETYPE* src, int& srcSamples) = 0;
    virtual int transposeStereo(SAMPLETYPE* dst, const SAMPLETYPE* src, int& srcSamples) = 0;
    virtual int transposeMulti(SAMPLETYPE* dst, const SAMPLETYPE* src, int& srcSamples) = 0;

public:
    TransposerBase() = default;
    virtual ~TransposerBase() = default;

    static TransposerBase* newInstance(Algorithm algorithm);

    virtual void resetRegisters() = 0;
    virtual void setRate(double newRate) { rate = newRate; }
    virtual void setChannels(int channels) { numChannels = channels; }
    virtual int getLatency() const { return 0; }

    int transpose(FIFOSampleBuffer& dest, FIFOSampleBuffer& src);
};

class RateTransposer : public FIFOProcessor {
protected:
    AAFilter* pAAFilter = nullptr;
    TransposerBase* pTransposer = nullptr;

    FIFOSampleBuffer inputBuffer;
    FIFOSampleBuffer outputBuffer;
    FIFOSampleBuffer midBuffer;

    bool bUseAAFilter = true;
    double uRate = 1.0;

    void processSamples(const SAMPLETYPE* src, uint numSamples);

public:
    RateTransposer();
    ~RateTransposer() override;

    static RateTransposer* newInstance();

    FIFOSamplePipe* getOutput() { return &outputBuffer; }
    FIFOSamplePipe* getStore() { return &midBuffer; }

    AAFilter* getAAFilter() { return pAAFilter; }
    void enableAAFilter(bool newMode) { bUseAAFilter = newMode; }
    bool isAAFilterEnabled() const { return bUseAAFilter; }

    void setRate(double newRate);
    void setChannels(int channels);
    int getLatency() const;
    int isEmpty() const override;

    void putSamples(const SAMPLETYPE* samples, uint numSamples) override;
    void clear() override;
};

} // namespace soundtouch

#endif // RateTransposer_H
