#pragma once
#include <string_view>
#include <imgui.h>
class Module {
public:
    virtual ~Module() = default;

virtual std::string_view name() const noexcept = 0;
virtual std::string_view category() const noexcept { return "Misc"; }
virtual int priority() const noexcept { return 100; }   // ← добавь эту строку
virtual int page() const noexcept { return 0; }
virtual int subpage() const noexcept { return 0; }
    // Что модуль делает когда включён/выключен.
    // Для хуков не нужно — хук ставится всегда, а модуль просто флаг читает.
    // Для "лёгкой силы" — тут вызываешь метод игры, ставишь патч, etc.
    virtual void onEnable()  {}
    virtual void onDisable() {}

    // Детальные настройки модуля — рисуются в отдельном окне по кнопке "Settings"
    bool isSettingsOpen() const noexcept { return settingsOpen_; }
    void setSettingsOpen(bool v) noexcept { settingsOpen_ = v; }

    // Каждый кадр, пока модуль включён. Для фич, которым нужен тик.
    virtual void onTick() {}

    // UI-часть модуля. ImGui-контекст должен быть активен.
    // Внутри — SETTINGS_RENDER() или ручной ImGui-код.
    virtual void onRender() {}
    
    virtual void onWindow() {}
    
    virtual void onDrawList(ImDrawList* dl) {}

    bool isEnabled() const noexcept { return enabled_; }
    void setEnabled(bool v) {
        if (enabled_ == v) return;
        enabled_ = v;
        v ? onEnable() : onDisable();
    }

protected:
    bool enabled_ = false;
    bool settingsOpen_ = false;

    
};
