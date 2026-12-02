#pragma once
#include <string>
#include <vector>
#include <mutex>

// OpenSL ES звук: WAV из .h-массива (как шрифты), play по имени.
// Потокобезопасно: play() зовут из любых потоков (auth-тред, хуки), а update() —
// каждый кадр из render-треда; без блокировок players_/sounds_ рвутся.
class SoundManager {
public:
    static SoundManager& get();

    // Ленивая инициализация OpenSL-движка. Безопасно вызывать многократно.
    bool init();

    bool initialized() const { return engine_ != nullptr; }
    const char* lastError() const { return lastError_.c_str(); }

    // Регистрация WAV (PCM 8/16/24/32-int или 32-float, 1-2 канала) из памяти.
    bool registerSound(const std::string& name, const unsigned char* wav, unsigned int len);

    // Проигрывание по имени; lazy-init внутри. Не бросает, не крашит при отсутствии.
    bool play(const std::string& name, float volume = 1.0f);

    // Убирает доигравшие плееры. Звать раз в кадр (NotificationManager::render уже зовёт).
    void update();

    void shutdown();

    struct Sound {
        int sampleRate = 0;
        int channels = 0;
        std::vector<short> pcm;
        float duration = 0.0f;
    };

private:
    void updateLocked(); // вызывать под m_

    SoundManager() = default;
    ~SoundManager() = default;
    SoundManager(const SoundManager&) = delete;
    SoundManager& operator=(const SoundManager&) = delete;

    mutable std::recursive_mutex m_; // recursive: play() → update(), init() → registerSound()

    void* engine_ = nullptr;    // SLObjectItf
    void* engineItf_ = nullptr; // SLEngineItf
    void* mix_ = nullptr;       // SLObjectItf
    std::string lastError_;
    std::vector<std::pair<std::string, Sound>> sounds_;

    struct Player {
        void* obj = nullptr; // SLObjectItf
        double deadline = 0.0;
    };
    std::vector<Player> players_;

    const Sound* find(const std::string& name) const;
};
