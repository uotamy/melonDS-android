#include "OboeCallback.h"
#include "MelonDSAudio.h"
#include "types.h"
#include "Platform.h"
#include "SPU.h"
#include <algorithm>

using namespace melonDS;

#define INTERNAL_FRAME_RATE 59.8260982880808f

OboeCallback::OboeCallback(int volume, void (*onErrorCallback)(void), std::ostream* recordingStream) : _volume(volume), onErrorCallback(onErrorCallback), _recordingStream(recordingStream) {
    audioSampleFrac = 0;
}

oboe::DataCallbackResult
OboeCallback::onAudioReady(oboe::AudioStream *stream, void *audioData, int32_t numFrames) {
    auto currentInstance = activeInstance.lock();

    if (!currentInstance)
    {
        memset(audioData, 0, numFrames * sizeof(u16) * 2);
        return oboe::DataCallbackResult::Continue;
    }

    int len = numFrames;

    double skew = std::clamp(60.0 / INTERNAL_FRAME_RATE, 0.995, 1.005);
    currentInstance->setAudioOutputSkew(skew);

    int len_in = getNumSamplesOut(len);
    if (len_in > numFrames) len_in = numFrames;

    int num_in = -1;
    bool ffAudioManaged = false;
    if (MelonDSAndroid::isFastForwardAudioActive())
    {
        num_in = MelonDSAndroid::readFastForwardAudio((s16*) audioData, len_in);
        ffAudioManaged = (num_in >= 0);
    }

    if (num_in < 0)
    {
        num_in = currentInstance->readAudioOutput((s16*) audioData, len_in);
    }

    if (num_in < 1)
    {
        memset(audioData, 0, len * sizeof(s16) * 2);
        return oboe::DataCallbackResult::Continue;
    }

    if (_volume < 256)
    {
        s16* samples = (s16*) audioData;
        for (int i = 0; i < num_in * 2; i++)
            samples[i] = ((s32) samples[i] * _volume) >> 8;
    }

    if (num_in < len_in)
    {
        if (ffAudioManaged)
        {
            s16* samples = (s16*) audioData;
            const int fadeFrames = std::min(num_in, 16);
            const int fadeStart = num_in - fadeFrames;
            for (int i = 0; i < fadeFrames; i++)
            {
                const int32_t gain = fadeFrames - i;
                const int idx = (fadeStart + i) * 2;
                samples[idx] = static_cast<s16>((static_cast<int32_t>(samples[idx]) * gain) / fadeFrames);
                samples[idx + 1] = static_cast<s16>((static_cast<int32_t>(samples[idx + 1]) * gain) / fadeFrames);
            }
            memset(samples + num_in * 2, 0, static_cast<size_t>(len_in - num_in) * sizeof(s16) * 2);
        }
        else
        {
            int last = num_in - 1;

            for (int i = num_in; i < len_in; i++)
                ((u32*)audioData)[i] = ((u32*)audioData)[last];
        }
    }

    if (_recordingStream) [[unlikely]]
        _recordingStream->write((char*) audioData, numFrames * sizeof(s16) * 2);

    return oboe::DataCallbackResult::Continue;
}

void OboeCallback::onErrorAfterClose(oboe::AudioStream* stream, oboe::Result result)
{
    if (result == oboe::Result::ErrorDisconnected && onErrorCallback != nullptr) {
        onErrorCallback();
    }
}

int OboeCallback::getNumSamplesOut(int len)
{
    // TODO: adjust to game speed
    float f_len_in = len /* * (curFPS/60.0)*/;
    f_len_in += audioSampleFrac;
    int len_in = (int) floor(f_len_in);
    audioSampleFrac = f_len_in - len_in;

    return len_in;
}