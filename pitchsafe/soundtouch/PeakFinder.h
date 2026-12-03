#ifndef _PeakFinder_H_
#define _PeakFinder_H_

namespace soundtouch {

class PeakFinder {
protected:
    int minPos = 0;
    int maxPos = 0;

    double calcMassCenter(const float* data, int firstPos, int lastPos) const;
    int findCrossingLevel(const float* data, float level, int peakpos, int direction) const;
    int findGround(const float* data, int peakpos, int direction) const;
    double getPeakCenter(const float* data, int peakpos) const;

public:
    PeakFinder() = default;
    double detectPeak(const float* data, int minPos, int maxPos);
};

} // namespace soundtouch

#endif // _PeakFinder_H_
