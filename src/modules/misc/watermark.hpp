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
    bool initApi();
    void refreshRoom();

    bool showAccount_ = true;
    bool showRoom_ = false;
    int position_ = 0; // 0 = справа, 1 = по центру

    bool apiReady_ = false;
    void* photonNetworkClass_ = nullptr;
    void* roomClass_ = nullptr;
    void* miGetCurrentRoom_ = nullptr;
    void* miRoomGetName_ = nullptr;

    std::string roomName_;
    uint64_t frame_ = 0;
};
