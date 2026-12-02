#include "modules/misc/chams.hpp"
#include "core/module_registry.hpp"
#include "game/gameFuncs.hpp"
#include "game/il2cpp_oop.hpp"
#include "Includes/log.h"
#include <imgui.h>

std::string_view chams::name()     const noexcept { return "Chams"; }
std::string_view chams::category() const noexcept { return "Misc"; }
int              chams::page()     const noexcept { return 1; }

namespace {

constexpr int kWorldScanInterval = 15;
int g_worldTick = 0;

// Шейдер для игроков: Unlit/Color в приоритете, GUI/Text Shader — fallback как в
// старом XtraHax (у скинов вершинный alpha=1, поэтому GUI/Text Shader их не съедает).
IL2CPP::Object g_chamsShader;

// Шейдер для мира: СТРОГО непрозрачный Unlit/Color. GUI/Text Shader /
// Sprites/Default — transparent+ZWrite Off, у мировых мешей вершинный alpha=0,
// поэтому мир через них "исчезает".
IL2CPP::Object g_worldShader;

IL2CPP::Object findShader(const char* name) {
    IL2CPP::Class shaderClass = IL2CPP::Class::fromName("UnityEngine.CoreModule", "UnityEngine", "Shader");
    if (!shaderClass.valid()) return {};
    IL2CPP::Method m = shaderClass.getMethod("Find", 1);
    return m.valid() ? m(name) : IL2CPP::Object{};
}

// Никакого "залипания" неудачи: если при первом тике il2cpp ещё не готов,
// Shader.Find вернёт null — пробуем снова на следующем тике, пока не найдём.
void ensureChamsShader() {
    if (g_chamsShader.valid()) return;
    for (const char* n : { "Unlit/Color", "GUI/Text Shader", "Sprites/Default" }) {
        g_chamsShader = findShader(n);
        if (g_chamsShader.valid()) { LOGI("chams: shader='%s'", n); return; }
    }
}

void ensureWorldShader() {
    if (g_worldShader.valid()) return;
    g_worldShader = findShader("Unlit/Color");
    if (!g_worldShader.valid()) LOGE("chams: Unlit/Color not found yet, world = color-only");
}

void setColorOnMaterial(IL2CPP::Object material, const Color& c) {
    if (!material.valid()) return;

    if (auto sc = material.getMethod("set_color", 1); sc.valid()) { sc(c); return; }

    // Новые Unity (URP/HDRP) не всегда имеют material.color — пробуем свойства шейдера
    auto hasProp = material.getMethodMatch("HasProperty", 1, "System.String");
    if (!hasProp.valid()) return;
    for (const char* pn : { "_BaseColor", "_Color", "_TintColor" }) {
        IL2CPP::Object has = hasProp(monoStringfy(pn));
        if (has.valid() && il2cpp_object_unbox && *(bool*)il2cpp_object_unbox(has.get())) {
            if (auto sp = material.getMethodMatch("SetColor", 2, "System.String"); sp.valid()) {
                sp(monoStringfy(pn), c);
                return;
            }
        }
    }
}

void applyRenderer(IL2CPP::Object renderer, const Color& c, bool swapShader, void* shader) {
    if (!renderer.valid()) return;

    IL2CPP::Object material = renderer.getMethod("get_sharedMaterial", 0)();
    if (!material.valid())
        material = renderer.getMethod("get_material", 0)();
    if (!material.valid()) return;

    if (swapShader)
        if (auto ss = material.getMethod("set_shader", 1); ss.valid()) ss(shader);

    setColorOnMaterial(material, c);
}

void applyPlayer(void* player, const Color& c, bool swapShader) {
    // cachedPtr (m_CachedPtr по +0x10) — базовая защита от уничтоженных объектов
    if (!player || !*(void**)((uintptr_t)player + 0x10)) return;

    IL2CPP::Object go(get_gameObject(player));
    if (!go.valid()) return;

    applyRenderer(go.getComponentInChildren("UnityEngine.Renderer", true), c, swapShader, g_chamsShader.get());
}

} // namespace

void chams::onTick() {
    ensureChamsShader();

    Color c(color[0], color[1], color[2], 1.f);

    {
        std::vector<void*> fresh;
        {
            std::lock_guard<std::mutex> lk(playersMutex);
            fresh = players;   // копия, не swap: список персистентный, его чистит ESP
        }
        for (void* p : fresh)
            applyPlayer(p, c, g_chamsShader.valid());
    }

    if (world && ++g_worldTick >= kWorldScanInterval) {
        g_worldTick = 0;

        ensureWorldShader();
        // Подменяем шейдер мира ТОЛЬКО на непрозрачный Unlit/Color; иначе шейдер
        // вообще не трогаем — иначе мир становится прозрачным/невидимым.
        bool swapWorldShader = g_worldShader.valid();

        // FindObjectsOfType возвращает только живые объекты — старых указателей тут нет по определению
        IL2CPP::Array renderers = IL2CPP::findObjectsOfType("UnityEngine.Renderer");
        uint32_t n = renderers.valid() ? renderers.length() : 0;
        for (uint32_t i = 0; i < n; ++i)
            applyRenderer(renderers.at(i), c, swapWorldShader, g_worldShader.get());
    }
}

void chams::onDisable() {
    g_worldTick = 0;

    Color white(1.f, 1.f, 1.f, 1.f);
    std::vector<void*> fresh;
    {
        std::lock_guard<std::mutex> lk(playersMutex);
        fresh = players;
    }
    ensureChamsShader();
    for (void* p : fresh)
        applyPlayer(p, white, g_chamsShader.valid());
}

void chams::onRender() {
    ImGui::ColorEdit3("Color", color, ImGuiColorEditFlags_NoInputs);
    ImGui::Checkbox("World (all objects)", &world);
}

REGISTER_MODULE(chams)
