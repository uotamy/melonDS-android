#ifndef AAFilter_H
#define AAFilter_H

#include "STTypes.h"
#include "FIFOSampleBuffer.h"

namespace soundtouch {

class FIRFilter;

class AAFilter {
protected:
    FIRFilter* pFIR = nullptr;
    double cutoffFreq = 0.5;
    uint length = 0;

    void calculateCoeffs();

public:
    explicit AAFilter(uint length);
    ~AAFilter();

    void setCutoffFreq(double newCutoffFreq);
    void setLength(uint newLength);
    uint getLength() const;

    uint evaluate(SAMPLETYPE* dest, const SAMPLETYPE* src, uint numSamples, uint numChannels) const;
    uint evaluate(FIFOSampleBuffer& dest, FIFOSampleBuffer& src) const;
};

} // namespace soundtouch

#endif // AAFilter_H
