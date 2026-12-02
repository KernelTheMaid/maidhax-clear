#include "modules/misc/orbit.hpp"
#include "core/module_registry.hpp"
#include "game/gameFuncs.hpp"
#include "game/il2cpp_oop.hpp"
#include "Includes/log.h"
#include <imgui.h>
#include <algorithm>
#include <cmath>
#include <unordered_set>

std::string_view orbit::name() const noexcept { return "Orbit"; }
std::string_view orbit::category() const noexcept { return "Misc"; }
int orbit::page() const noexcept { return 1; }

namespace {

constexpr int kRefreshIntervalTicks = 30;
constexpr float kPi = 3.14159265358979f;

bool transformAlive(const IL2CPP::Object& t) {
    void* tp = t.get();
    return tp && isMemoryReadable((uintptr_t)tp + 0x10, sizeof(void*)) &&
           *(void**)((uintptr_t)tp + 0x10);
}

// Локальный игрок: gameEngine-хук кладёт self в gameEngineInstance,
// сам игрок (hm) лежит в поле GameEngine +0x120.
bool resolvePlayerTransform(void** outTransform) {
    *outTransform = nullptr;

    void* ge = gameEngineInstance.load(std::memory_order_acquire);
    if (ge && isMemoryReadable((uintptr_t)ge + 0x120, sizeof(void*))) {
        void* hm = *(void**)((uintptr_t)ge + 0x120);
        if (hm && isMemoryReadable((uintptr_t)hm, sizeof(void*))) {
            IL2CPP::Object hmObj(hm);
            if (hmObj.valid()) {
                IL2CPP::Object t = hmObj.getTransform();
                if (t.valid() && transformAlive(t)) { *outTransform = t.get(); return true; }
            }
        }
    }

    // fallback: камера всегда рядом с игроком
    if (void* cam = get_curCamera()) {
        IL2CPP::Object camObj(cam);
        IL2CPP::Object t = camObj.getTransform();
        if (t.valid() && transformAlive(t)) { *outTransform = t.get(); return true; }
    }
    return false;
}

} // namespace

void orbit::onEnable() {
    lastTick_ = std::chrono::steady_clock::now();
}

void orbit::onDisable() {
    targets_.clear();
    playerTransform_ = nullptr;
    refreshCooldown_ = 0;
}

void orbit::rebuildTargets() {
    targets_.clear();

    void* playerT = playerTransform_;
    IL2CPP::Object playerGO;
    if (playerT) {
        IL2CPP::Object pt(playerT);
        playerGO = pt.getGameObject();
    }

    std::unordered_set<void*> seen;
    auto collect = [&](const char* typeName) {
        IL2CPP::Array arr = IL2CPP::findObjectsOfType(typeName);
        uint32_t n = arr.valid() ? arr.length() : 0;
        for (uint32_t i = 0; i < n; ++i) {
            IL2CPP::Object comp = arr.at(i);
            if (!comp.valid()) continue;

            IL2CPP::Object t = comp.getTransform();
            if (!t.valid() || !transformAlive(t)) continue;

            void* tp = t.get();
            if (tp == playerT) continue;                       // сам игрок
            if (!seen.insert(tp).second) continue;             // дубли между типами
            if (playerGO.valid() && t.getGameObject() == playerGO.get())
                continue;                                      // всё, что прицеплено к игроку

            targets_.push_back(t);
        }
    };

    if (spinRigidbodies) collect("UnityEngine.Rigidbody");
    if (spinPhotonSync)  collect("PhotonTransformView");
}

void orbit::onTick() {
    auto now = std::chrono::steady_clock::now();
    float dt = std::chrono::duration<float>(now - lastTick_).count();
    lastTick_ = now;
    if (dt <= 0.f || dt > 0.1f) dt = 0.016f;

    void* pT = nullptr;
    if (!resolvePlayerTransform(&pT)) return;
    playerTransform_ = pT;

    if (--refreshCooldown_ <= 0 || targets_.empty()) {
        rebuildTargets();
        refreshCooldown_ = kRefreshIntervalTicks;
    }
    if (targets_.empty()) return;

    IL2CPP::Object playerObj(pT);
    Vector3 center = playerObj.getPosition();

    float rad = degPerSec * dt * kPi / 180.f;
    float s = sinf(rad), c = cosf(rad);

    for (int i = (int)targets_.size() - 1; i >= 0; --i) {
        IL2CPP::Object& t = targets_[i];
        if (!transformAlive(t)) {
            targets_.erase(targets_.begin() + i);
            continue;
        }

        Vector3 off = t.getPosition() - center;
        if (off.x == 0.f && off.z == 0.f) continue;

        Vector3 rotated{ off.x * c - off.z * s, off.y, off.x * s + off.z * c };
        t.setPosition(center + rotated);
    }
}

void orbit::onRender() {
    ImGui::SliderFloat("Degrees/sec", &degPerSec, -720.f, 720.f, "%.0f");
    ImGui::Checkbox("Rigidbodies", &spinRigidbodies);
    ImGui::Checkbox("Photon transform sync", &spinPhotonSync);
    ImGui::Text("Objects: %d", (int)targets_.size());
}

REGISTER_MODULE(orbit)
