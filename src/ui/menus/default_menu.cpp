#include "ui/menu.hpp"
#include "ui/menu_registry.hpp"
#include "core/module_manager.hpp"
#include <imgui.h>

class DefaultMenu : public Menu {
public:
    std::string_view name() const noexcept override { return "Default"; }

    void render() override {
        ImGui::SetNextWindowSize(ImVec2(850, 500), ImGuiCond_Once);
        ImGui::SetNextWindowPos(ImVec2(200, 100), ImGuiCond_Once);

        if (ImGui::Begin("MaidHax")) {
            ImGui::TextDisabled("MaidHax v0.1");
            ImGui::Separator();
            ModuleManager::drawAll();
        }
        ImGui::End();
    }
};

