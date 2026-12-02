#pragma once
#include "core/module.hpp"
#include <atomic>
#include <string>

class playerKicker : public Module {
public:
    std::string_view name()     const noexcept override;
    std::string_view category() const noexcept override;
    int              page()     const noexcept override;

    void onEnable()  override;
    void onDisable() override;
    void onTick()    override;
    void onRender()  override;

private:
    bool  initApi();
    void  kickAll();

    bool  apiReady = false;
    void* miGetPlayerListOthers = nullptr;
    void* miCloseConnection     = nullptr;
    void* miDestroyAll     = nullptr;
    std::atomic<int> kickedCount{0};
};
