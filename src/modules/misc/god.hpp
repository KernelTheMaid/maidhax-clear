#pragma once
#include "core/module.hpp"

class God : public Module {
public:
    std::string_view name() const noexcept override;      // ← без тела
    std::string_view category() const noexcept override;  // ← без тела
    int page() const noexcept override;
    bool notifyOnBlock = true;                             // ← поле с инициализатором

    void onRender() override;                              // ← без тела
};
