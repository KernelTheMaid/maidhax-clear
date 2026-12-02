#pragma once
#include "core/module.hpp"
#include "core/module_registry.hpp"
#include "ui/ImGuiFileBrowser.hpp"
#include "ui/texture_loader.hpp"
#include "game/il2cpp_oop.hpp"
#include <atomic>
#include <cstdint>
#include <memory>
#include <mutex>
#include <string>
#include <thread>
#include <vector>

class tamagotchi : public Module {
public:
    std::string_view name()     const noexcept override { return "Tamagotchi"; }
    std::string_view category() const noexcept override { return "Misc"; }
    int              page()     const noexcept override { return 4; }

    ~tamagotchi() override;

    void onEnable()   override;
    void onDisable()  override;
    void onTick()     override;
    void onRender()   override;
    void onWindow()   override;
    void onDrawList(ImDrawList* dl) override;

private:
    // ---- ресурсы ----
    struct Frame {
        std::string        path;
        tex::DecodedImage  decoded;   // CPU-side, заполняет worker
        tex::LoadedTexture tex;       // GL-side, заливает render-поток
    };
    struct Anim {
        std::string        name;
        float              fps = 6.0f;
        std::vector<Frame> frames;
    };
    struct Need {
        std::string              name;
        float                    value       = 100.0f; // 0..100
        float                    decayPerMin = 0.5f;   // распад в минуту
        float                    crit        = 30.0f;  // ниже — жалуется
        std::vector<std::string> phrases;              // реплики потребности
    };

    // Полностью загруженный тамагочи (json + кадры)
    struct LoadedSet {
        std::string              dir;
        std::string              displayName;
        std::vector<Anim>        anims;
        int                      idleIdx   = -1;
        int                      walkIdx   = -1;
        float                    height    = 96.0f;   // высота спрайта на экране, px
        float                    walkSpeed = 140.0f;  // px/сек
        float                    offsetY   = 0.0f;    // смещение от низа экрана
        bool                     isStatic  = false;   // не двигается
        float                    chatColor[3] = {0.341f, 0.851f, 0.341f}; // #57D957
        std::vector<std::string> messages;            // обычные реплики
        std::vector<Need>        needs;               // потребности
    };

    // ---- загрузка ----
    void requestLoad(const std::string& dir);
    void workerRun(std::string dir);
    static bool parseInfoJson(const std::string& path, LoadedSet& out);
    static bool readFrameFiles(const std::string& dir, LoadedSet& out);

    // ---- чат (DisplayMessage(6), как в chatSender) ----
    bool        initChatApi();
    IL2CPP::Object ensureManager();
    bool        sendChat(const std::string& msg, bool forceSystem = false);
    std::string chatLine(const std::string& text);   // <color=#..>имя:</color>текст
    bool        onServer();                          // PlayerList() непустой

    // ---- AI/анимация (game thread, onTick) ----
    void chooseNextState();

    enum State { ST_IDLE = 0, ST_WALK = 1 };

    std::mutex mx_;                 // состояние AI/анимации
    State      state_      = ST_IDLE;
    int        curAnim_    = -1;    // индекс в LoadedSet::anims
    int        curFrame_   = 0;
    float      pos_        = 0.0f;  // x левого края спрайта, px
    bool       posInit_    = false; // выставлен ли pos_ по центру
    float      dir_        = 1.0f;
    float      animTime_   = 0.0f;
    float      stateTime_  = 0.0f;
    uint64_t   lastTickMs_ = 0;

    // ---- загруженный сет (render thread владеет GL-текстурами) ----
    std::mutex setMx_;
    std::unique_ptr<LoadedSet> loadedSet_;   // активный
    std::unique_ptr<LoadedSet> readySet_;    // декодирован worker'ом, ждёт upload
    std::vector<tex::LoadedTexture> staleTex_;  // GL-текстуры на удаление

    // ---- worker ----
    std::thread         worker_;
    std::atomic<bool>   loadRequested_{false};
    std::string         loadDir_;
    std::mutex          loadDirMx_;
    std::atomic<bool>   loading_{false};
    std::atomic<bool>   loadFailed_{false};

    // ---- кэш размеров экрана (render thread -> game thread) ----
    std::atomic<float> displayW_{0.0f};
    std::atomic<float> displayH_{0.0f};

    // ---- потребности (runtime, копия LoadedSet::needs) ----
    std::vector<Need> needs_;      // под mx_

    // ---- статичный режим ----
    bool  staticMode_ = false;     // под mx_
    float staticX_    = 0.5f;      // 0..1 — доля ширины экрана

    // ---- контекстное меню (даблтап по спрайту, render thread) ----
    bool   ctxOpen_      = false;
    int    ctxOpenFrame_ = -1;
    ImVec2 ctxPos_       = ImVec2(0.0f, 0.0f);
    ImVec2 spriteMin_    = ImVec2(0.0f, 0.0f);
    ImVec2 spriteMax_    = ImVec2(0.0f, 0.0f);

    // ---- чат ----
    bool     chatApiReady_ = false;
    uint64_t nextChatAt_   = 0;
    IL2CPP::Object   lmTypeObj_;
    IL2CPP::Method   findMi_;
    IL2CPP::Method   displayMi_;
    int      findArgc_ = 1;
    std::string tagBuf_     = "";
    std::string startTagBuf_ = "";
    std::string closeTagBuf_ = "";
    bool localOnly_ = false;
    bool systemMsg_ = true;
    float chatColor_[3] = {0.341f, 0.851f, 0.341f};  // #57D957
    bool  announceJoin_ = true;
    bool  wasOnServer_  = false;

    // ---- UI ----
    ImGuiFileBrowser tamBrowser_{"Выбери info.json тамагочи",
                                ImGuiFileBrowser::LockRoot};
    std::string selectedDir_;
    float  scaleUser_   = 1.0f;   // множитель размера
    float  speedUser_   = 1.0f;   // множитель скорости
    bool   chatEnabled_ = true;
    int    chatMinSec_  = 25;
    int    chatMaxSec_  = 90;
    bool   uiInitialized_ = false;
};
