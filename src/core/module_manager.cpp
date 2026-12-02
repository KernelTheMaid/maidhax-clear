#include "core/module_manager.hpp"
#include "core/module_registry.hpp"
#include "ui/config/config_manager.hpp"
#include <imgui.h>
#include <map>
#include <vector>
#include <string>

void ModuleManager::tickAll() {
    ModuleRegistry::get().tickAll();
}

void ModuleManager::drawAll() {
    auto& all = ModuleRegistry::get().all();
    if (all.empty()) {
        ImGui::TextDisabled("No modules registered");
        return;
    }

    // Группируем по категории
    std::map<std::string_view, std::vector<Module*>> byCat;
    for (auto& m : all) byCat[m->category()].push_back(m.get());

    if (!ImGui::BeginTabBar("##module_tabs")) return;

    for (auto& [cat, mods] : byCat) {
        // string_view в char* — нужен null-terminated, поэтому через std::string
        std::string catStr(cat);
        if (ImGui::BeginTabItem(catStr.c_str())) {
            for (auto* m : mods) {
                std::string nameStr(m->name());

                // Toggle
                bool en = m->isEnabled();
                if (ImGui::Checkbox(nameStr.c_str(), &en)) {
                    m->setEnabled(en);
                }

                // Кнопка настроек на той же строке; детали — в отдельном окне
                ImGui::SameLine();
                std::string btn = "Settings##" + nameStr;
                if (ImGui::SmallButton(btn.c_str()))
                    m->setSettingsOpen(!m->isSettingsOpen());
            }
            ImGui::EndTabItem();
        }
    }
    ImGui::EndTabBar();

    drawSettingsWindows();
}

void ModuleManager::drawPage(int page, int subpage) {
    auto& all = ModuleRegistry::get().all();
    bool any = false;
    for (auto& m : all) {
        if (m->page() != page || m->subpage() != subpage) continue;
        any = true;

        bool en = m->isEnabled();
        std::string nameStr(m->name());
        if (ImGui::Checkbox(nameStr.c_str(), &en)) m->setEnabled(en);

        ImGui::SameLine();
        std::string btn = "Settings##" + nameStr;
        if (ImGui::SmallButton(btn.c_str()))
            m->setSettingsOpen(!m->isSettingsOpen());
    }
    if (!any) ImGui::TextDisabled("No modules here yet");

    drawSettingsWindows();
}

void ModuleManager::drawSettingsWindows() {
    // меню может звать drawPage несколько раз за кадр — окна рисуем один раз
    static int lastFrame = -1;
    int frame = ImGui::GetFrameCount();
    if (lastFrame == frame) return;
    lastFrame = frame;

    auto& all = ModuleRegistry::get().all();
    for (auto& m : all) {
        if (!m->isSettingsOpen()) continue;

        std::string title = std::string(m->name()) + " - settings";
        ImGui::SetNextWindowSize(ImVec2(460, 420), ImGuiCond_FirstUseEver);
        bool open = true;
        if (ImGui::Begin(title.c_str(), &open, ImGuiWindowFlags_NoCollapse)) {
            m->onRender();
            ConfigManager::get().drawPresetUI(m.get());
        }
        ImGui::End();

        if (!open) m->setSettingsOpen(false);
    }
}
