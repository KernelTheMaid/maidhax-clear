#include "ui/sound/sound_manager.hpp"

#include <SLES/OpenSLES.h>
#include <android/log.h>
#include <cmath>
#include <cstring>
#include <chrono>

#include "ui/sounds/notify.h"
#include "ui/sounds/warning.h"
#include "ui/sounds/error.h"

#define SNDLOGE(...) __android_log_print(ANDROID_LOG_ERROR, "maidhax-snd", __VA_ARGS__)

static double nowSec() {
    using namespace std::chrono;
    return duration<double>(steady_clock::now().time_since_epoch()).count();
}

static unsigned short rd16(const unsigned char* p) {
    return (unsigned short)(p[0] | (p[1] << 8));
}

static unsigned int rd32(const unsigned char* p) {
    return (unsigned int)(p[0] | (p[1] << 8) | (p[2] << 16) | (p[3] << 24));
}

// Кусок WAV -> 16-bit PCM. Понимает PCM 8/16/24/32-int, 32-float, WAVE_FORMAT_EXTENSIBLE.
static bool decodeWav(const unsigned char* d, unsigned int len, SoundManager::Sound& out) {
    if (len < 12) return false;
    if (std::memcmp(d, "RIFF", 4) != 0 || std::memcmp(d + 8, "WAVE", 4) != 0) return false;

    unsigned int pos = 12;
    unsigned int fmtOff = 0, fmtSize = 0, dataOff = 0, dataSize = 0;
    while (pos + 8 <= len) {
        unsigned int cs = rd32(d + pos + 4);
        if (std::memcmp(d + pos, "fmt ", 4) == 0) { fmtOff = pos + 8; fmtSize = cs; }
        else if (std::memcmp(d + pos, "data", 4) == 0) { dataOff = pos + 8; dataSize = cs; }
        pos += 8 + cs + (cs & 1);
    }
    if (!fmtSize || !dataSize || fmtSize < 16 || fmtOff + fmtSize > len || !dataOff || dataOff + dataSize > len) return false;

    unsigned short format = rd16(d + fmtOff);
    unsigned short channels = rd16(d + fmtOff + 2);
    unsigned int rate = rd32(d + fmtOff + 4);
    unsigned short bits = rd16(d + fmtOff + 14);

    // extensible: субформат- GUID лежит по смещению +24, первые 2 байта = код формата
    if (format == 0xFFFE && fmtSize >= 40) format = rd16(d + fmtOff + 24);

    if (format != 1 && format != 3) return false;
    if ((format == 1 && bits != 8 && bits != 16 && bits != 24 && bits != 32) ||
        (format == 3 && bits != 32)) return false;
    if (!channels || channels > 2 || rate < 4000 || rate > 96000) return false;

    unsigned int bytesPerSample = bits / 8;
    unsigned int frameBytes = bytesPerSample * channels;
    unsigned int frames = dataSize / frameBytes;
    if (!frames) return false;

    out.sampleRate = (int)rate;
    out.channels = (int)channels;
    out.pcm.reserve((size_t)frames * channels);

    const unsigned char* p = d + dataOff;
    auto readSample = [&](unsigned int ch) -> float {
        const unsigned char* s = p + (size_t)ch * bytesPerSample;
        switch (bits) {
            case 8:  return ((int)s[0] - 128) / 128.0f;
            case 16: return (short)rd16(s) / 32768.0f;
            case 24: {
                int v = s[0] | (s[1] << 8) | (s[2] << 16);
                if (v & 0x800000) v |= ~0xFFFFFF;
                return v / 8388608.0f;
            }
            default:
                if (format == 3) {
                    float f;
                    std::memcpy(&f, s, 4);
                    return f;
                }
                return (int)rd32(s) / 2147483648.0f;
        }
    };

    for (unsigned int f = 0; f < frames; ++f) {
        for (unsigned int c = 0; c < channels; ++c) {
            float v = readSample(c);
            if (v > 1.0f) v = 1.0f;
            if (v < -1.0f) v = -1.0f;
            out.pcm.push_back((short)(v * 32767.0f));
        }
        p += frameBytes;
    }
    out.duration = (float)frames / (float)rate;
    return true;
}

SoundManager& SoundManager::get() {
    static SoundManager inst;
    return inst;
}

bool SoundManager::init() {
    std::lock_guard<std::recursive_mutex> lock(m_);
    if (engine_) return true;

    SLObjectItf eng = nullptr;
    SLresult r = slCreateEngine(&eng, 0, nullptr, 0, nullptr, nullptr);
    if (r != SL_RESULT_SUCCESS || !eng) { lastError_ = "slCreateEngine failed"; return false; }

    r = (*eng)->Realize(eng, SL_BOOLEAN_FALSE);
    if (r != SL_RESULT_SUCCESS) { (*eng)->Destroy(eng); lastError_ = "engine Realize failed"; return false; }

    SLEngineItf ef = nullptr;
    r = (*eng)->GetInterface(eng, SL_IID_ENGINE, &ef);
    if (r != SL_RESULT_SUCCESS || !ef) { (*eng)->Destroy(eng); lastError_ = "GetInterface engine failed"; return false; }

    SLObjectItf outmix = nullptr;
    r = (*ef)->CreateOutputMix(ef, &outmix, 0, nullptr, nullptr);
    if (r != SL_RESULT_SUCCESS || !outmix) { (*eng)->Destroy(eng); lastError_ = "CreateOutputMix failed"; return false; }

    r = (*outmix)->Realize(outmix, SL_BOOLEAN_FALSE);
    if (r != SL_RESULT_SUCCESS) { (*outmix)->Destroy(outmix); (*eng)->Destroy(eng); lastError_ = "mix Realize failed"; return false; }

    engine_ = (void*)eng;
    engineItf_ = (void*)ef;
    mix_ = (void*)outmix;

    registerSound("notify",  snd_notify_wav,  (unsigned int)sizeof(snd_notify_wav));
    registerSound("warning", snd_warning_wav, (unsigned int)sizeof(snd_warning_wav));
    registerSound("error",   snd_error_wav,   (unsigned int)sizeof(snd_error_wav));
    return true;
}

bool SoundManager::registerSound(const std::string& name, const unsigned char* wav, unsigned int len) {
    std::lock_guard<std::recursive_mutex> lock(m_);
    Sound s;
    if (!decodeWav(wav, len, s)) {
        SNDLOGE("registerSound(%s): bad wav", name.c_str());
        return false;
    }
    for (auto& e : sounds_) {
        if (e.first == name) { e.second = std::move(s); return true; }
    }
    sounds_.push_back(std::make_pair(name, std::move(s)));
    return true;
}

const SoundManager::Sound* SoundManager::find(const std::string& name) const {
    std::lock_guard<std::recursive_mutex> lock(m_);
    for (const auto& e : sounds_)
        if (e.first == name) return &e.second;
    return nullptr;
}

bool SoundManager::play(const std::string& name, float volume) {
    std::lock_guard<std::recursive_mutex> lock(m_);
    updateLocked();
    if (!init()) return false;
    const Sound* s = find(name);
    if (!s || s->pcm.empty()) return false;

    SLDataLocator_BufferQueue loc = { SL_DATALOCATOR_BUFFERQUEUE, 1 };
    SLDataFormat_PCM fmt = {};
    fmt.formatType = SL_DATAFORMAT_PCM;
    fmt.numChannels = (SLuint32)s->channels;
    fmt.samplesPerSec = (SLuint32)(s->sampleRate * 1000); // в миллигерцах!
    fmt.bitsPerSample = SL_PCMSAMPLEFORMAT_FIXED_16;
    fmt.containerSize = SL_PCMSAMPLEFORMAT_FIXED_16;
    fmt.channelMask = (s->channels == 1)
        ? SL_SPEAKER_FRONT_CENTER
        : (SL_SPEAKER_FRONT_LEFT | SL_SPEAKER_FRONT_RIGHT);
    fmt.endianness = SL_BYTEORDER_LITTLEENDIAN;

    SLDataSource src = { &loc, &fmt };
    SLDataLocator_OutputMix locMix = { SL_DATALOCATOR_OUTPUTMIX, (SLObjectItf)mix_ };
    SLDataSink sink = { &locMix, nullptr };

    const SLInterfaceID ids[2] = { SL_IID_BUFFERQUEUE, SL_IID_VOLUME };
    const SLboolean reqs[2] = { SL_BOOLEAN_TRUE, SL_BOOLEAN_FALSE };

    SLObjectItf player = nullptr;
    SLEngineItf ef = (SLEngineItf)engineItf_;
    SLresult r = (*ef)->CreateAudioPlayer(ef, &player, &src, &sink, 2, ids, reqs);
    if (r != SL_RESULT_SUCCESS || !player) { lastError_ = "CreateAudioPlayer failed"; return false; }

    r = (*player)->Realize(player, SL_BOOLEAN_FALSE);
    if (r != SL_RESULT_SUCCESS) { (*player)->Destroy(player); lastError_ = "player Realize failed"; return false; }

    SLBufferQueueItf bq = nullptr;
    if ((*player)->GetInterface(player, SL_IID_BUFFERQUEUE, &bq) != SL_RESULT_SUCCESS || !bq) {
        (*player)->Destroy(player);
        lastError_ = "GetInterface BUFFERQUEUE failed";
        return false;
    }

    if (volume != 1.0f) {
        SLVolumeItf vol = nullptr;
        if ((*player)->GetInterface(player, SL_IID_VOLUME, &vol) == SL_RESULT_SUCCESS && vol) {
            int mb = (int)(2000.0f * std::log10(volume > 0.0f ? volume : 0.0001f));
            if (mb > 0) mb = 0;
            if (mb < -3200) mb = -3200;
            (*vol)->SetVolumeLevel(vol, (SLmillibel)mb);
        }
    }

    (*bq)->Clear(bq);
    r = (*bq)->Enqueue(bq, s->pcm.data(), (SLuint32)(s->pcm.size() * sizeof(short)));
    if (r != SL_RESULT_SUCCESS) { (*player)->Destroy(player); lastError_ = "Enqueue failed"; return false; }

    SLPlayItf pl = nullptr;
    if ((*player)->GetInterface(player, SL_IID_PLAY, &pl) == SL_RESULT_SUCCESS && pl)
        (*pl)->SetPlayState(pl, SL_PLAYSTATE_PLAYING);

    Player p;
    p.obj = (void*)player;
    p.deadline = nowSec() + (double)s->duration + 0.3;
    players_.push_back(p);
    return true;
}

void SoundManager::update() {
    std::lock_guard<std::recursive_mutex> lock(m_);
    updateLocked();
}

void SoundManager::updateLocked() {
    if (players_.empty()) return;
    double now = nowSec();
    for (size_t i = 0; i < players_.size();) {
        if (now >= players_[i].deadline) {
            SLObjectItf obj = (SLObjectItf)players_[i].obj;
            if (obj) {
                // стопим до Destroy: убивать играющий плеер нельзя (краш внутри OpenSL)
                SLPlayItf pl = nullptr;
                if ((*obj)->GetInterface(obj, SL_IID_PLAY, &pl) == SL_RESULT_SUCCESS && pl)
                    (*pl)->SetPlayState(pl, SL_PLAYSTATE_STOPPED);
                (*obj)->Destroy((SLObjectItf)obj);
            }
            players_.erase(players_.begin() + i);
        } else {
            ++i;
        }
    }
}

void SoundManager::shutdown() {
    std::lock_guard<std::recursive_mutex> lock(m_);
    for (auto& p : players_) {
        SLObjectItf obj = (SLObjectItf)p.obj;
        if (obj) {
            SLPlayItf pl = nullptr;
            if ((*obj)->GetInterface(obj, SL_IID_PLAY, &pl) == SL_RESULT_SUCCESS && pl)
                (*pl)->SetPlayState(pl, SL_PLAYSTATE_STOPPED);
            (*obj)->Destroy((SLObjectItf)obj);
        }
    }
    players_.clear();
    for (auto& e : sounds_) e.second.pcm.clear();
    sounds_.clear();
    if (mix_) { SLObjectItf m = (SLObjectItf)mix_; (*m)->Destroy(m); mix_ = nullptr; }
    if (engine_) { SLObjectItf e2 = (SLObjectItf)engine_; (*e2)->Destroy(e2); engine_ = nullptr; engineItf_ = nullptr; }
}
