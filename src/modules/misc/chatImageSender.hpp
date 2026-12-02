#pragma once
#include "core/module.hpp"
#include "game/il2cpp_oop.hpp"
#include "ui/ImGuiFileBrowser.hpp"
#include "core/module_registry.hpp"
#include <string>
#include <vector>
#include <cstdint>
#include <mutex>
#include <atomic>
#include <algorithm>

class chatImageSender : public Module {
public:
    std::string_view name()     const noexcept override { return "Chat Image"; }
    std::string_view category() const noexcept override { return "Misc"; }
    int              page()     const noexcept override { return 4; }

    void onEnable()  override;
    void onDisable() override;
    void onTick()    override;
    void onRender()  override;

private:
    enum RenderMode {
        DIRECT_HEX       = 0,
        PALETTE_MEDIAN   = 1,
        GRAYSCALE_ASCII  = 2,
    };

    // Один "уровень качества" в лесенке авто-подбора.
    struct AutoLevel {
        int sizeTag;        // 1..7 (жёсткий лимит)
        int precisionW;     // ширина рендера в символах
        int paletteSize;    // для PALETTE_MEDIAN
        int renderMode;     // DIRECT_HEX / PALETTE_MEDIAN / GRAYSCALE_ASCII
        int maxChars;       // бюджет чанка
    };

    std::string imagesDir =
        "/storage/emulated/0/Android/data/com.catsbit.sandbox3d/files/images/";

    // ---- файловый браузер (единственный способ выбора) ----
    ImGuiFileBrowser imgBrowser{"Pick image", ImGuiFileBrowser::LockRoot | ImGuiFileBrowser::Thumbnails};
    std::string selectedImg;                 // полный путь к выбранному

    // ---- активные параметры рендера ----
    int   precisionW   = 42;
    float aspectMul    = 1.2f;
    int   renderMode   = PALETTE_MEDIAN;
    int   paletteSize  = 64;
    bool  invert       = false;
    int   sizeTag      = 5;
    int   maxChars     = 16000;
    bool  sendAsSystem = true;

    // ---- качество рендера ----
    bool  flattenAlpha = true;   // прозрачные пиксели -> фон (иначе "решето" на PNG с альфой)
    float bgCol[3]     = {1.0f, 1.0f, 1.0f};
    bool  dither       = true;   // упорядоченный дизеринг (только палитра)
    int   ditherAmp    = 36;     // сила дизеринга
    int   maxRows      = 0;      // 0 = без ограничения

    // ---- защита от переноса строк чатом ----
    bool  wrapGuard    = true;   // зажать ширину под реальную ширину чата
    float chatFrac     = 0.55f;  // доля ширины экрана, занимаемая текстом чата
    std::atomic<int>  screenW{-1};     // -1 ещё не спрашивали, 0 спросить не смогли
    std::atomic<bool> screenTried{false};

    // ---- предпочтения игрока ----
    bool  autoQuality  = true;
    int   colorPref    = 52;     // 0..100 : цвет vs размер
    int   sharpPref    = 75;     // 0..100 : детализация vs размер
    int   maxSizeTag   = 5;      // 1..7  : максимальный размер шрифта
    bool  debugMode    = false;  // показать микрокрутилки

    // ---- состояние авто-подбора ----
    std::vector<AutoLevel> autoLevels;
    int         currentAutoLevel = -1;
    int         lastWorkingLevel = -1;
    std::string pendingImgPath;
    int         lastColorPref    = -1;
    int         lastSharpPref    = -1;
    int         lastMaxSizeTag   = -1;

    // кэш рендера
    std::string lastKey;
    std::string lastText;

    // кэш stbi_info
    std::string cachedSrcPath;
    int         cachedSrcW = 0;
    int         cachedSrcH = 0;

    // ---- очередь на отправку ----
    std::vector<std::string> pendingQueue;
    size_t                   pendingQueueIdx = 0;
    uint64_t                 pendingGen      = 0;
    uint64_t                 lastSendTickMs  = 0;
    bool                     pendingSend     = false;   // guarded by pendingMx
    std::mutex               pendingMx;
    int                      sendCooldownMs  = 150;

    std::atomic<int>  lastSentSize{0};
    std::atomic<bool> lastSentOk{false};

    // il2cpp_oop кэш
    bool           apiReady    = false;
    IL2CPP::Class  lmClass    {nullptr};
    IL2CPP::Object lmTypeObj;
    IL2CPP::Class  objectClass{nullptr};
    IL2CPP::Method findMi;
    const char*    findName   = "";
    int            findArgc   = -1;

    bool           initApi();
    IL2CPP::Object ensureManager();
    bool           sendMessage(const std::string& msg);

    void        initFiles();
    std::string renderImage(const std::string& path);
    std::string renderColorBlocks (const uint8_t* rgba, int w, int h, int outW, int outH);
    std::string renderGrayscaleAscii(const uint8_t* rgba, int w, int h, int outW, int outH);
    void        enqueueSend(const std::string& txt);
    void        cancelQueue();

    // ---- качество / геометрия ----
    void flattenAlphaInPlace(uint8_t* rgba, size_t n) const;
    int  queryScreenWidth();
    void computeGeom(int w, int h, int& outW, int& outH) const;

    // ---- auto-tune ----
    void buildAutoLevels();
    void applyAutoLevel(int level);
    void startAutoSend(const std::string& path);
    void sendImageSmart(const std::string& path);

    std::string wrapWithSizeTag(const std::string& s) const;
    void        refreshSrcDim(const std::string& path);

    std::vector<std::string> splitMessage(const std::string& msg, int budget) const;
};
