#pragma once
#include "core/module.hpp"

class chams : public Module {
public:
    std::string_view name() const noexcept override;
    std::string_view category() const noexcept override;
    int page() const noexcept override;

    void onDisable() override;
    void onTick() override;
    void onRender() override;

    float color[3] = {1.0f, 0.0f, 0.0f};
    bool  world    = false;
};
