#pragma once
#include "core/module.hpp"
#include <string>

class speedHack : public Module {
public:
    std::string_view name() const noexcept override;      
    std::string_view category() const noexcept override;
    int page() const noexcept override;
    float v;
    
    void onRender() override;
    void onTick() override;
    void onDisable() override;   
};
