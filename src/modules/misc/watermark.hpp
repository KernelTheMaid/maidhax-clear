#pragma once
#include "core/module.hpp"
#include <cstdint>
#include <string>

class Watermark : public Module {
public:
    std::string_view name() const noexcept override;
    std::string_view category() const noexcept override;
    int page() const noexcept override;

    void onDrawList(ImDrawList* dl) override;
    void onRender() override;

private:
    bool showAccount_ = true;
    int position_ = 0; // 0 = справа, 1 = по центру

    uint64_t frame_ = 0;
};
