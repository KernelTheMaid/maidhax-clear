#pragma once
#include <cstdint>
#include "core/module.hpp"

class HeliHeight : public Module {
public:
    std::string_view name() const noexcept override;
    std::string_view category() const noexcept override;
    int page() const noexcept override;

    float effectiveHeight = 9999.f;

    void onEnable() override;
    void onTick() override;
    void onRender() override;

private:
    void applyAll();

    uint32_t frames_ = 0;
};
