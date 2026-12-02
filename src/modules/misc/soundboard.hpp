#pragma once
#include "core/module.hpp"
#include "ui/ImGuiFileBrowser.hpp"
#include <atomic>
#include <mutex>
#include <string>
#include <vector>

// Soundboard: передаёт звуки из wav-файлов в войс игры (Dissonance) вместо микрофона.
// Точка инъекции — Dissonance.Audio.Capture.BasicMicrophoneCapture::SendFrame:
// перед отправкой кадра в энкодер (Opus -> сеть) перезаписываем содержимое
// поля _frame сэмплами из файла. После конца файла микрофон продолжается сам.
class soundboard : public Module {
public:
    std::string_view name() const noexcept override;
    std::string_view category() const noexcept override;
    int page() const noexcept override;

    void onDisable() override;
    void onTick() override;
    void onRender() override;

    // Вызывается из хука SendFrame (игровой поток)
    void onSendFrame(void* self);

    float volume = 1.0f;

private:
    struct Sound {
        std::string name;
        std::string path;
        std::vector<float> mono;   // моно, в родном sample rate файла
        uint32_t rate = 48000;
    };

    void ensureHook();
    void resolveCaptureFormat();
    bool loadWavFile(const std::string& path, Sound& out, std::string& err);

    std::vector<Sound> sounds_;
    std::mutex playMx_;
    int    current_ = -1;       // индекс играющего звука
    double playPos_ = 0.0;      // позиция в сэмплах исходного rate
    std::atomic<bool> injecting_{false};

    bool hookInstalled_ = false;
    bool hookFailedLogged_ = false;
    int  formatProbeTick_ = 0;
    uint32_t targetRate_ = 48000;
    bool targetRateKnown_ = false;
    int  frameOffset_ = 0x40;   // fallback из дампа; точный резолвится по имени поля

    ImGuiFileBrowser browser_{"Выбрать wav", 0};
};
