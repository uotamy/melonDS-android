#ifndef InterpolateShannon_H
#define InterpolateShannon_H

#include "RateTransposer.h"

namespace soundtouch {

class InterpolateShannon : public TransposerBase {
protected:
    double fract = 0.0;

    void resetRegisters() override;
    int transposeMono(SAMPLETYPE* dst, const SAMPLETYPE* src, int& srcSamples) override;
    int transposeStereo(SAMPLETYPE* dst, const SAMPLETYPE* src, int& srcSamples) override;
    int transposeMulti(SAMPLETYPE* dst, const SAMPLETYPE* src, int& srcSamples) override;

public:
    InterpolateShannon();
    int getLatency() const override { return 3; }
};

} // namespace soundtouch

#endif // InterpolateShannon_H
