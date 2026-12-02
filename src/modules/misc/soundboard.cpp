#include "modules/misc/soundboard.hpp"
#include "core/module_registry.hpp"
#include "game/gameFuncs.hpp"
#include "game/il2cpp_oop.hpp"
#include "Includes/log.h"
#include "libs/dobbyshit.h"
#include <imgui.h>
#include <algorithm>
#include <cctype>
#include <cmath>
#include <cstring>
#include <cstdio>

std::string_view soundboard::name() const noexcept { return "Soundboard"; }
std::string_view soundboard::category() const noexcept { return "Misc"; }
int soundboard::page() const noexcept { return 1; }

namespace {

constexpr const char* kCaptureClass = "Dissonance.Audio.Capture.BasicMicrophoneCapture";
constexpr const char* kSoundsDir = "/storage/emulated/0/Android/data/com.catsbit.sandbox3d/files/sounds/";

void (*g_orig_SendFrame)(void* self) = nullptr;
void* g_hookTarget = nullptr;

void hook_SendFrame(void* self) {
    auto* sb = ModuleRegistry::get().find<soundboard>();
    if (sb) sb->onSendFrame(self);
    g_orig_SendFrame(self);
}

uint32_t readU16(const uint8_t* p) { return (uint32_t)p[0] | ((uint32_t)p[1] << 8); }
uint32_t readU32(const uint8_t* p) {
    return (uint32_t)p[0] | ((uint32_t)p[1] << 8) | ((uint32_t)p[2] << 16) | ((uint32_t)p[3] << 24);
}

// Разворачиваем WAV любого поддерживаемого формата в моно [-1, 1] float
bool decodeWav(const uint8_t* data, size_t size, std::vector<float>& outMono,
               uint32_t& outRate, std::string& err) {
    if (size < 44 || memcmp(data, "RIFF", 4) || memcmp(data + 8, "WAVE", 4)) {
        err = "not a RIFF/WAVE file";
        return false;
    }

    uint16_t audioFormat = 0, channels = 0, bits = 0;
    uint32_t rate = 0;
    const uint8_t* dataPtr = nullptr;
    uint32_t dataLen = 0;

    size_t pos = 12;
    while (pos + 8 <= size) {
        uint32_t chunkLen = readU32(data + pos + 4);
        if (!memcmp(data + pos, "fmt ", 4) && chunkLen >= 16) {
            audioFormat = readU16(data + pos + 8);
            channels    = readU16(data + pos + 10);
            rate        = readU32(data + pos + 12);
            bits        = readU16(data + pos + 22);
            if (audioFormat == 0xFFFE && chunkLen >= 26)      // WAVE_FORMAT_EXTENSIBLE
                audioFormat = readU16(data + pos + 24 + 8);   // SubFormat GUID, первые 2 байта
        } else if (!memcmp(data + pos, "data", 4)) {
            dataPtr = data + pos + 8;
            dataLen = chunkLen;
        }
        pos += 8 + chunkLen + (chunkLen & 1);   // chunks выровнены по 2 байтам
    }

    if (!dataPtr || !dataLen) { err = "no data chunk"; return false; }
    if (channels < 1 || channels > 2) { err = "unsupported channel count"; return false; }

    uint16_t bytesPerSample = bits / 8;
    if (bytesPerSample == 0 || bytesPerSample > 4) { err = "unsupported bit depth"; return false; }
    if (audioFormat != 1 && audioFormat != 3) { err = "unsupported format (need PCM int or IEEE float)"; return false; }
    if (audioFormat == 3 && bits != 32) { err = "float wav must be 32-bit"; return false; }

    outRate = rate ? rate : 48000;
    size_t frameBytes = (size_t)bytesPerSample * channels;
    size_t total = dataLen / frameBytes;
    outMono.reserve(total);

    for (size_t off = 0; off + frameBytes <= dataLen; off += frameBytes) {
        float acc = 0.f;
        for (uint16_t c = 0; c < channels; ++c) {
            const uint8_t* s = dataPtr + off + c * bytesPerSample;
            float v = 0.f;
            switch (bytesPerSample) {
                case 1:  v = ((int)s[0] - 128) / 128.f; break;
                case 2:  v = (int16_t)readU16(s) / 32768.f; break;
                case 3:  v = (int32_t)(s[0] | (s[1] << 8) | (s[2] << 16) |
                          ((s[2] & 0x80) ? 0xFF000000u : 0u)) / 8388608.f; break;
                case 4:
                    if (audioFormat == 3) memcpy(&v, s, 4);
                    else v = (float)(int32_t)readU32(s) / 2147483648.f;
                    break;
            }
            acc += v;
        }
        outMono.push_back(acc / channels);
    }
    return true;
}

std::string fileStem(const std::string& path) {
    size_t slash = path.find_last_of("/\\");
    size_t dot = path.find_last_of('.');
    size_t start = (slash == std::string::npos) ? 0 : slash + 1;
    size_t end = (dot != std::string::npos && dot > start) ? dot : path.size();
    return path.substr(start, end - start);
}

} // namespace

// ------------------------------------------------------------------
// Хук: подмена кадра микрофона перед отправкой в энкодер
// ------------------------------------------------------------------
void soundboard::onSendFrame(void* self) {
    if (!injecting_.load(std::memory_order_acquire)) return;

    void* frameArr = *(void**)((uintptr_t)self + frameOffset_);
    if (!frameArr) return;
    if (!isMemoryReadable((uintptr_t)frameArr, kArrayLengthOffset + 4)) return;

    uint32_t len = *(uint32_t*)((uintptr_t)frameArr + kArrayLengthOffset);
    if (!len || len > 65536) return;
    if (!isMemoryReadable((uintptr_t)frameArr + kArrayFirstItemOffset, (size_t)len * 4)) return;
    float* dst = (float*)((uintptr_t)frameArr + kArrayFirstItemOffset);

    std::lock_guard<std::mutex> lk(playMx_);
    if (current_ < 0 || current_ >= (int)sounds_.size()) {
        injecting_.store(false, std::memory_order_release);
        return;
    }
    Sound& s = sounds_[current_];
    double step = (double)s.rate / (double)targetRate_;

    for (uint32_t i = 0; i < len; ++i) {
        double srcIdx = playPos_ + (double)i * step;
        size_t i0 = (size_t)srcIdx;
        if (i0 >= s.mono.size()) {
            for (uint32_t j = i; j < len; ++j) dst[j] = 0.f;   // хвост кадра — тишина
            playPos_ = 0.0;
            current_ = -1;
            injecting_.store(false, std::memory_order_release);
            return;
        }
        float f0 = s.mono[i0];
        float f1 = (i0 + 1 < s.mono.size()) ? s.mono[i0 + 1] : f0;
        float frac = (float)(srcIdx - (double)i0);
        dst[i] = (f0 + (f1 - f0) * frac) * volume;
    }
    playPos_ += (double)len * step;
}

// ------------------------------------------------------------------
// Ленивый хук + формат захвата
// ------------------------------------------------------------------
void soundboard::ensureHook() {
    if (hookInstalled_) return;

    void* k = IL2CPP::resolveClassAnywherePublic(kCaptureClass);
    if (!k) {
        if (!hookFailedLogged_) {
            LOGE("soundboard: %s not found (Dissonance not loaded yet?)", kCaptureClass);
            hookFailedLogged_ = true;
        }
        return;
    }

    void* mi = il2cpp_class_get_method_from_name(k, "SendFrame", 0);
    if (!mi) {
        if (!hookFailedLogged_) {
            LOGE("soundboard: BasicMicrophoneCapture.SendFrame not found");
            hookFailedLogged_ = true;
        }
        return;
    }
    void* fn = *(void**)mi;
    if (!fn) return;

    if (DobbyHook(fn, (void*)hook_SendFrame, (void**)&g_orig_SendFrame) != 0) {
        if (!hookFailedLogged_) { LOGE("soundboard: DobbyHook failed"); hookFailedLogged_ = true; }
        return;
    }
    g_hookTarget = fn;
    hookInstalled_ = true;
    LOGI("soundboard: SendFrame hooked at %p", fn);

    if (il2cpp_class_get_fields && il2cpp_field_get_name && il2cpp_field_get_offset) {
        void* iter = nullptr;
        while (void* f = il2cpp_class_get_fields(k, &iter)) {
            const char* fn2 = il2cpp_field_get_name(f);
            if (fn2 && !strcmp(fn2, "_frame")) {
                frameOffset_ = il2cpp_field_get_offset(f);
                break;
            }
        }
    }
}

void soundboard::resolveCaptureFormat() {
    if (targetRateKnown_) return;

    IL2CPP::Array arr = IL2CPP::findObjectsOfType(kCaptureClass);
    if (!arr.valid() || arr.length() == 0) return;

    IL2CPP::Object cap = arr.at(0);
    if (!cap.valid()) return;

    IL2CPP::Object fmt = cap.getField("_format");
    if (!fmt.valid()) return;

    IL2CPP::Method sr = fmt.getMethod("get_SampleRate", 0);
    if (!sr.valid()) { targetRateKnown_ = true; return; }   // нет свойства — оставляем 48k

    IL2CPP::Object boxed = sr();
    if (boxed.valid() && il2cpp_object_unbox) {
        int32_t* v = (int32_t*)il2cpp_object_unbox(boxed.get());
        if (v && *v > 0) targetRate_ = (uint32_t)*v;
    }
    targetRateKnown_ = true;
    LOGI("soundboard: capture sample rate %u", targetRate_);
}

bool soundboard::loadWavFile(const std::string& path, Sound& out, std::string& err) {
    FILE* fp = fopen(path.c_str(), "rb");
    if (!fp) { err = "cannot open file"; return false; }
    fseek(fp, 0, SEEK_END);
    long size = ftell(fp);
    fseek(fp, 0, SEEK_SET);
    if (size <= 0 || size > 32 * 1024 * 1024) { fclose(fp); err = "file too big"; return false; }

    std::vector<uint8_t> buf((size_t)size);
    if (fread(buf.data(), 1, (size_t)size, fp) != (size_t)size) { fclose(fp); err = "read failed"; return false; }
    fclose(fp);

    if (!decodeWav(buf.data(), buf.size(), out.mono, out.rate, err)) return false;
    out.path = path;
    out.name = fileStem(path);
    return true;
}

// ------------------------------------------------------------------
// Module lifecycle
// ------------------------------------------------------------------
void soundboard::onDisable() {
    std::lock_guard<std::mutex> lk(playMx_);
    current_ = -1;
    playPos_ = 0.0;
    injecting_.store(false, std::memory_order_release);
}

void soundboard::onTick() {
    ensureHook();
    if (hookInstalled_ && !targetRateKnown_ && ++formatProbeTick_ >= 120) {
        formatProbeTick_ = 0;
        resolveCaptureFormat();
    }
}

void soundboard::onRender() {
    ImGui::SliderFloat("Volume", &volume, 0.f, 2.f, "%.2f");

    if (!hookInstalled_) {
        ImGui::TextDisabled("SendFrame not hooked yet (join a room with voice)");
    } else {
        ImGui::Text("Hooked, capture rate: %u Hz", targetRate_);
    }

    if (ImGui::Button("Pick .wav...")) {
        browser_.SetRootDir(kSoundsDir);
        browser_.SetExtensions({".wav"});
        browser_.SetEmbedMode(true, ImVec2(0, 260));
        browser_.Open();
    }
    if (browser_.IsOpen()) {
        browser_.Display();
        if (browser_.HasSelected()) {
            for (auto& path : browser_.GetSelected()) {
                Sound s;
                std::string err;
                if (loadWavFile(path, s, err)) {
                    std::lock_guard<std::mutex> lk(playMx_);
                    sounds_.push_back(std::move(s));
                    LOGI("soundboard: loaded '%s' (%zu samples @ %u Hz)",
                         sounds_.back().name.c_str(), sounds_.back().mono.size(), sounds_.back().rate);
                } else {
                    LOGE("soundboard: %s: %s", path.c_str(), err.c_str());
                }
            }
            browser_.ClearSelected();
        }
    }

    std::lock_guard<std::mutex> lk(playMx_);
    for (int i = 0; i < (int)sounds_.size(); ++i) {
        ImGui::PushID(i);
        if (ImGui::Button(sounds_[i].name.c_str())) {
            current_ = i;
            playPos_ = 0.0;
            injecting_.store(true, std::memory_order_release);
        }
        ImGui::PopID();
        if ((i % 4) != 3) ImGui::SameLine();
    }
    if (injecting_.load(std::memory_order_acquire) && ImGui::Button("Stop")) {
        current_ = -1;
        playPos_ = 0.0;
        injecting_.store(false, std::memory_order_release);
    }
}

REGISTER_MODULE(soundboard)
