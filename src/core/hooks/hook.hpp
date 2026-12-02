#pragma once
#include <string_view>

class Hook {
public:
    virtual ~Hook() = default;

    // --- идентификация ---
    virtual std::string_view name() const noexcept = 0;
    virtual int priority() const noexcept { return 100; }   // меньше = раньше

    // --- готовность ---
    // true = можно пробовать ставить сейчас.
    // libc-хуки — true всегда. Игровые — когда libil2cpp загружена.
    virtual bool isReady() const noexcept { return true; }

    // --- lifecycle ---
    // Не переопределять! Наследники пишут doInstall/doUninstall.
    bool install();
    void uninstall();
    bool isInstalled() const noexcept { return installed_; }

protected:
    virtual bool doInstall() = 0;
    virtual void doUninstall() = 0;

    bool installed_ = false;
};
