#ifndef FIRFilter_H
#define FIRFilter_H

#include "STTypes.h"

namespace soundtouch {

class FIRFilter {
protected:
    uint length = 0;
    uint lengthDiv8 = 0;
    uint resultDivFactor = 0;
    SAMPLETYPE resultDivider = 0;

    SAMPLETYPE* filterCoeffs = nullptr;
    SAMPLETYPE* filterCoeffsStereo = nullptr;

    virtual uint evaluateFilterStereo(SAMPLETYPE* dest, const SAMPLETYPE* src, uint numSamples) const;
    virtual uint evaluateFilterMono(SAMPLETYPE* dest, const SAMPLETYPE* src, uint numSamples) const;
    virtual uint evaluateFilterMulti(SAMPLETYPE* dest, const SAMPLETYPE* src, uint numSamples, uint numChannels) const;

public:
    FIRFilter() = default;
    virtual ~FIRFilter();

    static FIRFilter* newInstance();

    uint evaluate(SAMPLETYPE* dest, const SAMPLETYPE* src, uint numSamples, uint numChannels) const;
    uint getLength() const;
    virtual void setCoefficients(const SAMPLETYPE* coeffs, uint newLength, uint uResultDivFactor);
};

} // namespace soundtouch

#endif // FIRFilter_H
