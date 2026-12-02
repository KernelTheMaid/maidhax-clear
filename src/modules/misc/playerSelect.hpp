#pragma once
#include "core/module.hpp"
#include <string>
#include <vector>

class playerSelect : public Module {
public:
    std::string_view name() const noexcept override;
    std::string_view category() const noexcept override;
int page() const noexcept override;
    void onRender() override;

private:
    void refresh();

    int selectedIndex = -1;
    std::vector<void*>  cachedPlayers;
    std::vector<std::string> cachedNicks;
};
