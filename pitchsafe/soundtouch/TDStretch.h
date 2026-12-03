#ifndef TDStretch_H
#define TDStretch_H

#include "FIFOSampleBuffer.h"
#include "FIFOSamplePipe.h"
#include "STTypes.h"

namespace soundtouch {

#define DEFAULT_SEQUENCE_MS     0
#define DEFAULT_SEEKWINDOW_MS   0
#define DEFAULT_OVERLAP_MS      8

class TDStretch : public FIFOProcessor {
protected:
    int channels = 2;
    int sampleReq = 0;
    double tempo = 1.0;

    SAMPLETYPE* pMidBuffer = nullptr;
    SAMPLETYPE* pMidBufferUnaligned = nullptr;
    int overlapLength = 0;
    int seekLength = 0;
    int seekWindowLength = 0;
    int overlapDividerBitsNorm = 0;
    int overlapDividerBitsPure = 0;
    int slopingDivider = 0;
    int sampleRate = 44100;
    int sequenceMs = DEFAULT_SEQUENCE_MS;
    int seekWindowMs = DEFAULT_SEEKWINDOW_MS;
    int overlapMs = DEFAULT_OVERLAP_MS;

    unsigned long maxnorm = 0;
    float maxnormf = 1e8f;

    bool bQuickSeek = false;
    bool bAutoSeqSetting = true;
    bool bAutoSeekSetting = true;

    double skipFract = 0.0;
    double nominalSkip = 0.0;

    FIFOSampleBuffer outputBuffer;
    FIFOSampleBuffer inputBuffer;

    void acceptNewOverlapLength(int newOverlapLength);
    virtual void clearCrossCorrState();
    void calculateOverlapLength(int overlapMs);

    virtual double calcCrossCorr(const SAMPLETYPE* mixingPos, const SAMPLETYPE* compare, double& norm);
    virtual double calcCrossCorrAccumulate(const SAMPLETYPE* mixingPos, const SAMPLETYPE* compare, double& norm);

    virtual int seekBestOverlapPositionFull(const SAMPLETYPE* refPos);
    virtual int seekBestOverlapPositionQuick(const SAMPLETYPE* refPos);
    int seekBestOverlapPosition(const SAMPLETYPE* refPos);

    virtual void overlapStereo(SAMPLETYPE* output, const SAMPLETYPE* input) const;
    virtual void overlapMono(SAMPLETYPE* output, const SAMPLETYPE* input) const;
    virtual void overlapMulti(SAMPLETYPE* output, const SAMPLETYPE* input) const;

    void clearMidBuffer();
    void overlap(SAMPLETYPE* output, const SAMPLETYPE* input, uint ovlPos) const;

    void calcSeqParameters();
    void adaptNormal();
    void processSamples();

public:
    TDStretch();
    ~TDStretch() override;

    static TDStretch* newInstance();

    FIFOSamplePipe* getOutput() { return &outputBuffer; }
    FIFOSamplePipe* getInput() { return &inputBuffer; }

    void setTempo(double newTempo);
    void clear() override;
    void clearInput();
    void setChannels(int numChannels);
    void enableQuickSeek(bool enable);
    bool isQuickSeekEnabled() const;

    void setParameters(int sampleRate, int sequenceMS = -1, int seekwindowMS = -1, int overlapMS = -1);
    void getParameters(int* pSampleRate, int* pSequenceMs, int* pSeekWindowMs, int* pOverlapMs) const;

    void putSamples(const SAMPLETYPE* samples, uint numSamples) override;

    int getInputSampleReq() const { return sampleReq; }
    int getOutputBatchSize() const { return seekWindowLength - overlapLength; }
    int getLatency() const { return sampleReq; }
};

} // namespace soundtouch

#endif // TDStretch_H
