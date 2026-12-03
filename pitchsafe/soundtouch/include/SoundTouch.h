#ifndef SoundTouch_H
#define SoundTouch_H

#include "FIFOSamplePipe.h"
#include "STTypes.h"

namespace soundtouch {

#define SOUNDTOUCH_VERSION "2.3.3"
#define SOUNDTOUCH_VERSION_ID 20303

#define SETTING_USE_AA_FILTER       0
#define SETTING_USE_QUICKSEEK       1
#define SETTING_SEQUENCE_MS         2
#define SETTING_SEEKWINDOW_MS       3
#define SETTING_OVERLAP_MS          4
#define SETTING_NOMINAL_INPUT_SEQUENCE  5
#define SETTING_NOMINAL_OUTPUT_SEQUENCE 6
#define SETTING_INITIAL_LATENCY     7

class RateTransposer;
class TDStretch;

class SoundTouch : public FIFOProcessor {
private:
    RateTransposer* pRateTransposer = nullptr;
    TDStretch* pTDStretch = nullptr;

    double virtualRate = 1.0;
    double virtualTempo = 1.0;
    double virtualPitch = 1.0;

    bool bSrateSet = false;
    uint samplesExpectedOut = 0;
    long samplesOutput = 0;

    void calcEffectiveRateAndTempo();

protected:
    uint channels = 0;
    double rate = 1.0;
    double tempo = 1.0;

public:
    SoundTouch();
    ~SoundTouch() override;

    static const char* getVersionString();
    static uint getVersionId();

    void setRate(double newRate);
    void setRateChange(double newRate);
    void setTempo(double newTempo);
    void setTempoChange(double newTempo);
    void setPitch(double newPitch);
    void setPitchOctaves(double newPitch);
    void setPitchSemiTones(int newSemiTones);
    void setPitchSemiTones(double newSemiTones);

    void setChannels(uint numChannels);
    void setSampleRate(uint srate);
    uint numChannels() const { return channels; }

    double getInputOutputSampleRatio() const;

    void flush();
    void putSamples(const SAMPLETYPE* samples, uint numSamples) override;
    uint receiveSamples(SAMPLETYPE* output, uint maxSamples) override;
    uint receiveSamples(uint maxSamples) override;
    void clear() override;

    bool setSetting(int settingId, int value);
    int getSetting(int settingId) const;
    uint numUnprocessedSamples() const;
};

} // namespace soundtouch

#endif // SoundTouch_H
