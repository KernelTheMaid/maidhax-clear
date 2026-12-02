#pragma once
#include "core/module.hpp"

class fpsUnlocker : public Module {
public:
    std::string_view name() const noexcept override;      
    std::string_view category() const noexcept override;  
    int page() const noexcept override;
    
    int max = 120;
    
    void onEnable() override;
    void onRender() override;    
};
