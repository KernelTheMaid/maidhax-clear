#include "modules/misc/heliHeight.hpp"
#include "core/module_registry.hpp"
#include "Includes/log.h"
#include <imgui.h>
#include "game/il2cpp_oop.hpp"

std::string_view HeliHeight::name() const noexcept { return "Heli Height"; }
std::string_view HeliHeight::category() const noexcept { return "Misc"; }
int HeliHeight::page() const noexcept { return 2; }

namespace {
    // HelicopterController.EffectiveHeight, assembly-csharp, namespace ""
    constexpr uint32_t kEffectiveHeightOffset = 0x54;
    // периодичность нового поиска объектов (~0.5 c @60fps)
    constexpr uint32_t kRescanInterval = 30;
}

void HeliHeight::applyAll() {
    IL2CPP::ensureAttached();

    void* k = IL2CPP::Class::fromName("assembly-csharp", "", "HelicopterController").get();
    if (!k) return;

    for (auto& o : IL2CPP::ToVector(IL2CPP::findObjectsOfTypeAll(IL2CPP::Class(k)))) {
        if (!o.valid()) continue;

        // проверка m_CachedPtr — объект не уничтожен Unity
        void* cached = *(void**)((uintptr_t)o.get() + 0x10);
        if (!cached) continue;

        *(float*)((uintptr_t)o.get() + kEffectiveHeightOffset) = effectiveHeight;
    }
}

void HeliHeight::onEnable() {
    frames_ = 0;
}

void HeliHeight::onTick() {
    if (++frames_ % kRescanInterval != 1) return;
    applyAll();
}

void HeliHeight::onRender() {
    ImGui::SliderFloat("Effective Height", &effectiveHeight, 1.f, 20000.f, "%.0f");
}

REGISTER_MODULE(HeliHeight)
