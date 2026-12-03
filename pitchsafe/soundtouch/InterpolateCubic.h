#ifndef InterpolateCubic_H
#define InterpolateCubic_H

#include "RateTransposer.h"

namespace soundtouch {

class InterpolateCubic : public TransposerBase {
protected:
    double fract = 0.0;

    void resetRegisters() override;
    int transposeMono(SAMPLETYPE* dst, const SAMPLETYPE* src, int& srcSamples) override;
    int transposeStereo(SAMPLETYPE* dst, const SAMPLETYPE* src, int& srcSamples) override;
    int transposeMulti(SAMPLETYPE* dst, const SAMPLETYPE* src, int& srcSamples) override;

public:
    InterpolateCubic();
    int getLatency() const override { return 1; }
};

} // namespace soundtouch

#endif // InterpolateCubic_H
