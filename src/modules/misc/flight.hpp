#pragma once
#include "core/module.hpp"
#include <atomic>
#include <cstdint>
#include <mutex>

// Состояние модуля Flight. Хуки (src/hooks/game/flight.cpp) ловят Joystick::OnDrag /
// SensitiveJoystick::OnDrag и отдают self джойстика сюда, модуль читает с него оси
// и катает локального игрока относительно камеры.
class FlightState {
public:
    static FlightState& get();

    // self джойстика (Joystick / SensitiveJoystick). Оси ищутся в классе джойстика
    // по типу поля (*Axis*), имена horizontal/vertical; fallback — смещения 0x90/0x98.
    void rememberJoystick(void* instance);

    void* horizontal();
    void* vertical();
    int   captures();

    // Ввод оси с мёртвой зоной 0.07 (как в оригинале). 0 — если ось невалидна.
    float axisInput(void* axis);

private:
    FlightState() = default;

    std::mutex mx_;
    void* joystick_   = nullptr;
    void* horizontal_ = nullptr;
    void* vertical_   = nullptr;
    int   captures_   = 0;
};

class Flight : public Module {
public:
    std::string_view name() const noexcept override { return "Flight (dont working)"; }
    std::string_view category() const noexcept override { return "Misc"; }
    int page() const noexcept override { return 4; }

    void onDisable() override;
    void onTick() override;
    void onRender() override;

    // Вызывается из физик-хука (FlightFixedUpdate), как в оригинале.
    void applyVelocity();

    float flyAxis      = 0.0f;   // вертикальная тяга вверх/вниз
    float sideSpeed    = 12.0f;
    float forwardSpeed = 14.0f;
    float liftSpeed    = 7.0f;

    std::atomic<int> physicsTicks{0};

private:
    bool resolvePlayer();
    bool ensureRigidbody(void* ccc);

    void* ccc_       = nullptr;  // CustomCharacterController локального игрока
    void* rigidbody_ = nullptr;
    int   resolveCooldown_ = 0;
};
