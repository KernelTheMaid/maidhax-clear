#pragma once
#include "core/module.hpp"

class esp : public Module {
public:
    std::string_view name() const noexcept override;      
    std::string_view category() const noexcept override;  
    int page() const noexcept override;               

    void onDrawList(ImDrawList* dl) override;                            
};
