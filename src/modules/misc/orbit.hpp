#pragma once
#include "core/module.hpp"
#include "game/il2cpp_oop.hpp"
#include <chrono>
#include <string_view>
#include <vector>

// Orbit: вращает все Rigidbody- и PhotonTransformView-объекты вокруг локального игрока.
// Локальный игрок достаётся через hm из хука GameEngine::Update (gameEngineInstance,
// поле +0x120), fallback — камера. Таргеты собираются через IL2CPP::findObjectsOfType.
class orbit : public Module {
public:
    std::string_view name() const noexcept override;
    std::string_view category() const noexcept override;
    int page() const noexcept override;

    void onEnable() override;
    void onDisable() override;
    void onTick() override;
    void onRender() override;

    float degPerSec       = 90.0f;
    bool  spinRigidbodies = true;
    bool  spinPhotonSync  = true;

private:
    void rebuildTargets();

    std::vector<IL2CPP::Object> targets_;      // Transform* вращаемых объектов
    void* playerTransform_ = nullptr;
    int refreshCooldown_ = 0;
    std::chrono::steady_clock::time_point lastTick_{};
};
