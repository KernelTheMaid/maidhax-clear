#pragma once
#include "core/module.hpp"

class playerCount : public Module {
public:
    std::string_view name() const noexcept override;      
    std::string_view category() const noexcept override;  

    void onRender() override;                             
};
