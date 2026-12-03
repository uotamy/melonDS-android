#ifndef InterpolateLinear_H
#define InterpolateLinear_H

#include "RateTransposer.h"

namespace soundtouch {

class InterpolateLinearInteger : public TransposerBase {
protected:
    int iFract = 0;
    int iRate = 0;

    void resetRegisters() override;
    int transposeMono(SAMPLETYPE* dst, const SAMPLETYPE* src, int& srcSamples) override;
    int transposeStereo(SAMPLETYPE* dst, const SAMPLETYPE* src, int& srcSamples) override;
    int transposeMulti(SAMPLETYPE* dst, const SAMPLETYPE* src, int& srcSamples) override;

public:
    InterpolateLinearInteger();
    void setRate(double newRate) override;
};

class InterpolateLinearFloat : public TransposerBase {
protected:
    double fract = 0.0;

    void resetRegisters() override;
    int transposeMono(SAMPLETYPE* dst, const SAMPLETYPE* src, int& srcSamples) override;
    int transposeStereo(SAMPLETYPE* dst, const SAMPLETYPE* src, int& srcSamples) override;
    int transposeMulti(SAMPLETYPE* dst, const SAMPLETYPE* src, int& srcSamples) override;

public:
    InterpolateLinearFloat();
    void setRate(double newRate) override;
};

} // namespace soundtouch

#endif // InterpolateLinear_H
