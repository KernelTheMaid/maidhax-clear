#include "core/backend/app.hpp"

#include <pthread.h>
#include <unistd.h>
#include <ctime>
#include <curl/curl.h>
#include <imgui.h>
#include "ImGui/backends/imgui_impl_opengl3.h"

#include "Includes/log.h"
#include "Includes/utils.h"
#include "ui/fonts.hpp"
#include "ui/fonts/mplus-extrabold.h"
#include "ui/themes/default.hpp"
#include "ui/menu_registry.hpp"
#include "ui/notifications/notification_manager.hpp"
#include "core/module_registry.hpp"
#include "core/module_manager.hpp"
#include "core/hooks/hook_registry.hpp"
#include "script/script_engine.hpp"
#include "account/account.hpp"
#include "il2cpp/il2cpp_api.hpp"

namespace hx {

static const char* g_backend = "internal";
static bool g_imguiInited = false;
static int g_glWidth = 0;
static int g_glHeight = 0;

const char* backendName() { return g_backend; }
void setBackendName(const char* n) { g_backend = n; }

bool imguiReady() { return g_imguiInited; }
int screenWidth() { return g_glWidth; }
int screenHeight() { return g_glHeight; }

void imguiInit() {
    if (g_imguiInited) return;
    LOGI("hx::imguiInit");

    IMGUI_CHECKVERSION();
    ImGui::CreateContext();
    ImGuiIO& io = ImGui::GetIO();
    ImGuiStyle& style = ImGui::GetStyle();
    ImGui::StyleColorsDark();
    ImGui_ImplOpenGL3_Init("#version 300 es");

    robotFont.FontDataOwnedByAtlas = false;
    mplusFont.FontDataOwnedByAtlas = false;
    mplusLogo.FontDataOwnedByAtlas = false;

    io.Fonts->AddFontFromMemoryTTF(
        const_cast<uint8_t*>(MPLUSRounded1c_ExtraBold_ttf),
        sizeof(MPLUSRounded1c_ExtraBold_ttf), 28.f, &mplusFont,
        io.Fonts->GetGlyphRangesCyrillic());

    mplusLogoF = io.Fonts->AddFontFromMemoryTTF(
        const_cast<uint8_t*>(MPLUSRounded1c_ExtraBold_ttf),
        sizeof(MPLUSRounded1c_ExtraBold_ttf), 45.f, &mplusLogo,
        io.Fonts->GetGlyphRangesCyrillic());

    initThemes();

    io.ConfigWindowsMoveFromTitleBarOnly = false;
    io.IniFilename = nullptr;
    g_imguiInited = true;
}

void imguiResize(int w, int h) {
    if (w <= 0 || h <= 0) return;
    if (w == g_glWidth && h == g_glHeight) return;
    g_glWidth = w;
    g_glHeight = h;
    if (!g_imguiInited) return;
    ImGuiIO& io = ImGui::GetIO();
    io.DisplaySize = ImVec2((float)w, (float)h);
}

void imguiFrame() {
    if (!g_imguiInited) return;
    if (g_glWidth <= 0 || g_glHeight <= 0) return;

    // DeltaTime считаем сами: ImGui_ImplAndroid_NewFrame() требует ANativeWindow,
    // которого в external (EGL-хук) нет. DisplaySize поддерживает imguiResize().
    ImGuiIO& io = ImGui::GetIO();
    static double s_lastTime = 0.0;
    struct timespec ts;
    clock_gettime(CLOCK_MONOTONIC, &ts);
    double now = (double)ts.tv_sec + (double)ts.tv_nsec / 1e9;
    io.DeltaTime = (s_lastTime > 0.0 && now > s_lastTime)
                       ? (float)(now - s_lastTime) : (1.0f / 60.0f);
    s_lastTime = now;

    ImGui_ImplOpenGL3_NewFrame();
    ImGui::NewFrame();

    account::updateAvatarTexture();

    ModuleRegistry::get().drawAll(ImGui::GetBackgroundDrawList());
    script::renderFrame(ImGui::GetBackgroundDrawList());

    MenuRegistry::get().render();
    NotificationManager::get().render();

    ModuleRegistry::get().windowAll();

    ImGui::EndFrame();
    ImGui::Render();
    ImGui_ImplOpenGL3_RenderDrawData(ImGui::GetDrawData());
}

bool feedTouch(int action, float x, float y) {
    if (!g_imguiInited) return false;
    ImGuiIO& io = ImGui::GetIO();
    switch (action) {
        case 0: // ACTION_DOWN
            if (io.MouseDown[0]) io.AddMouseButtonEvent(0, false);
            io.AddMousePosEvent(x, y);
            io.AddMouseButtonEvent(0, true);
            break;
        case 1: // ACTION_UP
            io.AddMousePosEvent(x, y);
            io.AddMouseButtonEvent(0, false);
            break;
        case 2: // ACTION_MOVE
            io.AddMousePosEvent(x, y);
            break;
        case 3: // ACTION_CANCEL
            if (io.MouseDown[0]) io.AddMouseButtonEvent(0, false);
            break;
        default: break;
    }
    return wantMouse(x, y);
}

bool wantMouse(float x, float y) { return ImGui_WantMouse(x, y); }

// ---------------------------------------------------------------------------
// Потоки: игра + авторизация (общие для обоих бекендов)
// ---------------------------------------------------------------------------
void* hacksThread(void*) {
    LOGI("hacks: waiting for libil2cpp");
    while (getAbsoluteAddress("libil2cpp.so", 0) == 0) {
        sleep(1);
    }
    LOGI("hacks: libil2cpp loaded");
    InitIl2cppAPI();
    LOGI("hacks: inited il2cpp-api");
    int installedTotal = 0;
    for (;;) {
        int total = (int) HookRegistry::get().all().size();
        installedTotal += HookRegistry::get().tryInstallReady();
        if (installedTotal >= total) break;
        sleep(1);
    }
    LOGI("hacks: hooks installed: %d", installedTotal);
    return nullptr;
}

void* authThread(void*) {
    LOGI("auth_thread: start");
    account::init();
    bool ok = account::authenticate();
    if (ok) {
        LOGI("auth_thread: OK, user=%s", account::name().c_str());
        NotificationManager::get().add("Welcome, " + account::name());
    } else {
        LOGE("auth_thread: FAIL: %s", account::authError().c_str());
        NotificationManager::get().add("Auth failed: " + account::authError(), ERROR);
    }
    return nullptr;
}

void bootCore() {
    curl_global_init(CURL_GLOBAL_DEFAULT);

    if (!script::init()) {
        LOGE("Quirrel: init failed");
    } else {
        LOGI("Quirrel: ready");
    }
    HookRegistry::get().tryInstallReady();
}

void startThreads() {
    pthread_t auth_tid;
    pthread_create(&auth_tid, nullptr, authThread, nullptr);
    pthread_t hacks_tid;
    pthread_create(&hacks_tid, nullptr, hacksThread, nullptr);
}

// ---------------------------------------------------------------------------
// Единая точка входа мода (mod_main.cpp)
// ---------------------------------------------------------------------------
void detail::runMain() {
    static bool once = false;
    if (once) return;
    once = true;
    maidhax_main();
}

} // namespace hx
