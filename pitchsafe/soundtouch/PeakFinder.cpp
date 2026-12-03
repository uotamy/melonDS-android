#include "PeakFinder.h"

#include <algorithm>
#include <cmath>

namespace soundtouch {

double PeakFinder::calcMassCenter(const float* data, int firstPos, int lastPos) const {
    double sum = 0.0;
    double wsum = 0.0;
    for (int i = firstPos; i <= lastPos; ++i) {
        const double val = static_cast<double>(data[i]);
        sum += val * static_cast<double>(i);
        wsum += val;
    }
    if (wsum < 1e-12) {
        return 0.0;
    }
    return sum / wsum;
}

int PeakFinder::findCrossingLevel(const float* data, float level, int peakpos, int direction) const {
    float peakLevel = data[peakpos];
    int pos = peakpos;
    while ((pos >= minPos) && (pos <= maxPos)) {
        if (data[pos + direction] < level) {
            return pos;
        }
        pos += direction;
        if (pos <= minPos || pos >= maxPos) {
            break;
        }
        (void)peakLevel;
    }
    return -1;
}

int PeakFinder::findGround(const float* data, int peakpos, int direction) const {
    int pos = peakpos;
    int lowpos = peakpos;
    float minVal = data[peakpos];

    int climbCount = 0;
    while (pos > minPos && pos < maxPos) {
        const int nextPos = pos + direction;
        const float val = data[nextPos];
        if (val < minVal) {
            minVal = val;
            lowpos = nextPos;
            climbCount = 0;
        } else {
            ++climbCount;
            if (climbCount > 4) {
                break;
            }
        }
        pos = nextPos;
    }
    return lowpos;
}

double PeakFinder::getPeakCenter(const float* data, int peakpos) const {
    const int ground1 = findGround(data, peakpos, -1);
    const int ground2 = findGround(data, peakpos, 1);

    const float baseLevel = std::max(data[ground1], data[ground2]);
    const float halfLevel = 0.5f * (data[peakpos] + baseLevel);

    int gp1 = findCrossingLevel(data, halfLevel, peakpos, -1);
    int gp2 = findCrossingLevel(data, halfLevel, peakpos, 1);
    if (gp1 < minPos) gp1 = ground1;
    if (gp2 < minPos) gp2 = ground2;

    if (gp2 - gp1 <= 0) {
        return static_cast<double>(peakpos);
    }
    return calcMassCenter(data, gp1, gp2);
}

double PeakFinder::detectPeak(const float* data, int minP, int maxP) {
    minPos = minP;
    maxPos = maxP;

    if (minPos >= maxPos) {
        return static_cast<double>(minPos);
    }

    int peakpos = minPos;
    float maxVal = data[minPos];
    for (int i = minPos + 1; i <= maxPos; ++i) {
        if (data[i] > maxVal) {
            maxVal = data[i];
            peakpos = i;
        }
    }

    return getPeakCenter(data, peakpos);
}

} // namespace soundtouch
