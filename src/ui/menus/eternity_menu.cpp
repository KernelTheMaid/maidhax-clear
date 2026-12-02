#define IMGUI_DEFINE_MATH_OPERATORS
#include "ui/menu.hpp"
#include "ui/menu_registry.hpp"
#include "core/module_manager.hpp"
#include "ui/notifications/notification_manager.hpp"
#include "account/account.hpp"
#include "Includes/log.h"
#include "ui/fonts.hpp"
#include "ui/config/config_manager.hpp"
#include "../themes/default.hpp" // <-- Добавлен инклуд темы
#include <imgui.h>
#include <imgui_internal.h>
#include <GLES3/gl3.h>
#include <cmath>
#include <algorithm>
#include <atomic>
#include <pthread.h>
#include <string>

namespace {
    constexpr float kLeftWidth = 270.0f;
    constexpr float kHeaderHeight = 70.0f;
    constexpr float kOuterRounding = 17.0f;
    constexpr float kControlRounding = 11.0f;

    const ImVec4 kTextColor = ImVec4(0.96f, 0.96f, 0.96f, 1.00f);
    const ImVec4 kTextDisabledColor = ImVec4(0.52f, 0.52f, 0.55f, 1.00f);

    // Динамические цвета на основе активной темы
    inline ImVec4 GetWindowBg() { return activeTheme->bg; }
    inline ImVec4 GetPanelBg() { return ImVec4(activeTheme->bg.x + 0.02f, activeTheme->bg.y + 0.02f, activeTheme->bg.z + 0.02f, 1.0f); }
    inline ImVec4 GetCardBg() { return ImVec4(activeTheme->bg.x + 0.04f, activeTheme->bg.y + 0.04f, activeTheme->bg.z + 0.04f, 1.0f); }
    inline ImVec4 GetButtonBg() { return ImVec4(activeTheme->bg.x + 0.05f, activeTheme->bg.y + 0.05f, activeTheme->bg.z + 0.05f, 1.0f); }
    inline ImVec4 GetBorder() { return ImVec4(activeTheme->accent.x * 0.3f, activeTheme->accent.y * 0.3f, activeTheme->accent.z * 0.3f, 1.0f); }
    inline ImVec4 GetAccent() { return activeTheme->accent; }
    inline ImVec4 GetHover() { return activeTheme->hover; }
    std::atomic<bool> g_retryingAuth{false};

    void* retryAuthThread(void*) {
        account::init();
        account::authenticate();
        g_retryingAuth.store(false);
        return nullptr;
    }

    void PushEternityStyle() {
        ImGui::PushStyleVar(ImGuiStyleVar_WindowRounding, kOuterRounding);
        ImGui::PushStyleVar(ImGuiStyleVar_WindowBorderSize, 1.0f);
        ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(0, 0));
        ImGui::PushStyleVar(ImGuiStyleVar_ChildRounding, 14.0f);
        ImGui::PushStyleVar(ImGuiStyleVar_FrameRounding, kControlRounding);
        ImGui::PushStyleVar(ImGuiStyleVar_PopupRounding, 10.0f);
        ImGui::PushStyleVar(ImGuiStyleVar_ScrollbarRounding, 8.0f);
        ImGui::PushStyleVar(ImGuiStyleVar_ItemSpacing, ImVec2(8, 8));
        ImGui::PushStyleVar(ImGuiStyleVar_FramePadding, ImVec2(10, 8));

        ImGui::PushStyleColor(ImGuiCol_WindowBg, GetWindowBg());
        ImGui::PushStyleColor(ImGuiCol_ChildBg, GetPanelBg());
        ImGui::PushStyleColor(ImGuiCol_Border, GetBorder());
        ImGui::PushStyleColor(ImGuiCol_FrameBg, GetButtonBg());
        ImGui::PushStyleColor(ImGuiCol_FrameBgHovered, GetCardBg());
        ImGui::PushStyleColor(ImGuiCol_FrameBgActive, GetPanelBg());
        ImGui::PushStyleColor(ImGuiCol_CheckMark, GetHover());
        ImGui::PushStyleColor(ImGuiCol_SliderGrab, GetAccent());
        ImGui::PushStyleColor(ImGuiCol_SliderGrabActive, GetAccent());
        ImGui::PushStyleColor(ImGuiCol_Button, GetButtonBg());
        ImGui::PushStyleColor(ImGuiCol_ButtonHovered, GetCardBg());
        ImGui::PushStyleColor(ImGuiCol_ButtonActive, GetPanelBg());
        ImGui::PushStyleColor(ImGuiCol_Header, GetCardBg());
        ImGui::PushStyleColor(ImGuiCol_HeaderHovered, GetButtonBg());
        ImGui::PushStyleColor(ImGuiCol_HeaderActive, GetPanelBg());
        ImGui::PushStyleColor(ImGuiCol_Text, kTextColor);
        ImGui::PushStyleColor(ImGuiCol_TextDisabled, kTextDisabledColor);
    }

    void PopEternityStyle() {
        ImGui::PopStyleColor(17);
        ImGui::PopStyleVar(9);
    }

    bool DrawSidebarTab(const char* label, bool selected, float width, float height) {
        ImGui::PushID(label);
        ImVec2 min = ImGui::GetCursorScreenPos();
        bool pressed = ImGui::InvisibleButton("##tab", ImVec2(width, height));
        ImVec2 max = min + ImVec2(width, height);
        ImDrawList* draw = ImGui::GetWindowDrawList();

        ImU32 bg = ImGui::ColorConvertFloat4ToU32(selected ? GetCardBg() : GetButtonBg());
        ImU32 border = ImGui::ColorConvertFloat4ToU32(selected ? GetAccent() : GetBorder());

        draw->AddRectFilled(min, max, bg, 11.0f);
        draw->AddRect(min, max, border, 11.0f, 0, 1.0f);

        if (ImGui::IsItemHovered()) {
            ImVec4 hoverCol = activeTheme->hover;
            hoverCol.w = 0.045f;
            draw->AddRectFilled(min, max, ImGui::ColorConvertFloat4ToU32(hoverCol), 11.0f);
        }

        ImVec2 textSize = ImGui::CalcTextSize(label);
        ImVec2 textPos(min.x + 15.0f, min.y + (height - textSize.y) * 0.5f);
        draw->AddText(textPos, ImGui::ColorConvertFloat4ToU32(kTextColor), label);

        if (selected) {
            draw->AddRectFilled(
                ImVec2(min.x + 10.0f, max.y - 7.0f),
                ImVec2(max.x - 10.0f, max.y - 2.0f),
                ImGui::ColorConvertFloat4ToU32(GetAccent()), 3.0f);
        }

        ImGui::PopID();
        return pressed;
    }

    void DrawSidebarHeader(float width) {
        ImGui::PushFont(mplusLogoF);
        ImVec2 min = ImGui::GetCursorScreenPos();
        ImVec2 max = min + ImVec2(width, kHeaderHeight);
        ImDrawList* draw = ImGui::GetWindowDrawList();

        draw->AddRectFilled(min, max, ImGui::ColorConvertFloat4ToU32(GetAccent()), 14.0f);

        const char* title = "メイドハクス";
        ImVec2 size = ImGui::CalcTextSize(title);
        ImVec2 pos(min.x + (width - size.x) * 0.5f,
                   min.y + (kHeaderHeight - size.y) * 0.5f - 1.0f);
        
        
        draw->AddText(pos, IM_COL32(255, 255, 255, 255), title);
        ImGui::PopFont();
        ImGui::Dummy(ImVec2(width, kHeaderHeight));
    }

    void DrawAvatar(float size) {
        ImDrawList* draw = ImGui::GetWindowDrawList();
        ImVec2 pos = ImGui::GetCursorScreenPos();
        float radius = size * 0.5f;

        if (!account::hasAvatar()) {
            draw->AddCircleFilled(ImVec2(pos.x + radius, pos.y + radius), radius,
                                  IM_COL32(60, 60, 80, 255));
            std::string n = account::name();
            std::string initial = n.empty() ? "?" : n.substr(0, 1);
            draw->AddText(ImVec2(pos.x + radius - 8, pos.y + radius - 10),
                          IM_COL32(255, 255, 255, 255), initial.c_str());
            ImGui::Dummy(ImVec2(size, size));
            return;
        }

        draw->AddImageRounded(
            (ImTextureID)(intptr_t)account::avatarTexture(),
            pos,
            ImVec2(pos.x + size, pos.y + size),
            ImVec2(0, 0), ImVec2(1, 1),
            IM_COL32(255, 255, 255, 255),
            radius);
        ImGui::Dummy(ImVec2(size, size));
    }

    void DrawAccountCard(float width, float height) {
        ImVec2 min = ImGui::GetCursorScreenPos();
        ImVec2 max = min + ImVec2(width, height);
        ImDrawList* draw = ImGui::GetWindowDrawList();

        draw->AddRectFilled(min, max, ImGui::ColorConvertFloat4ToU32(GetCardBg()), 14.0f);

        ImGui::SetCursorScreenPos(min + ImVec2(12.0f, 13.0f));
        DrawAvatar(44.0f);

        std::string n = account::name();
        ImGui::SetCursorScreenPos(min + ImVec2(70.0f, 15.0f));
        ImGui::PushStyleColor(ImGuiCol_Text, kTextColor);
        ImGui::TextUnformatted(n.c_str());
        ImGui::PopStyleColor();

        ImGui::SetCursorScreenPos(min + ImVec2(70.0f, 40.0f));
        ImGui::PushStyleColor(ImGuiCol_Text, kTextDisabledColor);
        ImGui::TextUnformatted("Account");
        ImGui::PopStyleColor();

        ImGui::SetCursorScreenPos(max);
        ImGui::Dummy(ImVec2(0.0f, 0.0f)); // Фикс ошибки ImGUI
    }
}

class EternityMenu : public Menu {
public:
    std::string_view name() const noexcept override { return "Eternity"; }

    void render() override {
        if (!account::isAuthenticated()) {
            drawAuthWindow();
            return;
        }

        if (m_openTime < 0.f && isOpen()) m_openTime = ImGui::GetTime();
        drawToggle();
        if (!isOpen()) return;

        float progress = 1.0f;
        if (m_openTime >= 0.0f) {
            progress = (float)((ImGui::GetTime() - m_openTime) / kAnimDuration);
            progress = std::clamp(progress, 0.0f, 1.0f);
        }
        float eased = 1.0f - powf(1.0f - progress, 2.0f);

        ImGuiIO& io = ImGui::GetIO();
        ImVec2 currentSize(kFinalSize.x * eased, kFinalSize.y * eased);
        currentSize.x = std::max(currentSize.x, 120.0f);
        currentSize.y = std::max(currentSize.y, 100.0f);
        ImVec2 pos((io.DisplaySize.x - currentSize.x) * 0.5f,
                   (io.DisplaySize.y - currentSize.y) * 0.5f);

        ImGui::SetNextWindowPos(pos, ImGuiCond_Always);
        ImGui::SetNextWindowSize(currentSize, ImGuiCond_Always);

        PushEternityStyle();
        ImGui::Begin("##eternity_menu", nullptr,
                     ImGuiWindowFlags_NoTitleBar |
                     ImGuiWindowFlags_NoResize |
                     ImGuiWindowFlags_NoSavedSettings |
                     ImGuiWindowFlags_NoScrollbar);

        {
            ImVec2 p = ImGui::GetWindowPos();
            ImVec2 s = ImGui::GetWindowSize();
            ImGui::GetWindowDrawList()->AddRect(p, p + s,
                ImGui::ColorConvertFloat4ToU32(ImVec4(0.24f, 0.24f, 0.24f, 0.95f)),
                kOuterRounding, 0, 1.0f);
        }

        drawSidebar();
        ImGui::SameLine(0, 0);
        drawContent();

        ImGui::End();
        PopEternityStyle();
    }

private:
    void drawAuthWindow() {
        ImGuiIO& io = ImGui::GetIO();
        ImGui::SetNextWindowPos(ImVec2(io.DisplaySize.x * 0.5f - 200,
                                       io.DisplaySize.y * 0.5f - 100));
        ImGui::SetNextWindowSize(ImVec2(400, 240));
        ImGui::Begin("Auth Error", nullptr,
                     ImGuiWindowFlags_NoTitleBar |
                     ImGuiWindowFlags_NoResize |
                     ImGuiWindowFlags_NoSavedSettings);

        ImGui::PushStyleColor(ImGuiCol_Text, ImVec4(1.0f, 0.3f, 0.3f, 1.0f));
        ImGui::Text("Authorization Failed!");
        ImGui::PopStyleColor();

        ImGui::Text("HWID: %s", account::hwid().c_str());
        ImGui::Text("Error: %s", account::authError().c_str());
        ImGui::Text("\nContact support to activate this device.");

        if (g_retryingAuth.load()) {
            ImGui::TextColored(ImVec4(1, 1, 0, 1), "Retrying...");
        } else if (ImGui::Button("Retry")) {
            g_retryingAuth.store(true);
            pthread_t tid;
            pthread_create(&tid, nullptr, retryAuthThread, nullptr);
            pthread_detach(tid);
        }

        ImGui::End();
    }

    void drawToggle() {
        ImGui::SetNextWindowPos(ImVec2(22, 22), ImGuiCond_Once);
        ImGui::SetNextWindowSize(ImVec2(48, 32), ImGuiCond_Always);
        ImGui::Begin("##toggle", nullptr,
                     ImGuiWindowFlags_NoTitleBar |
                     ImGuiWindowFlags_NoResize |
                     ImGuiWindowFlags_NoMove |
                     ImGuiWindowFlags_NoBackground |
                     ImGuiWindowFlags_NoSavedSettings);

        ImGui::PushStyleVar(ImGuiStyleVar_FrameRounding, 9.0f);
        ImGui::PushStyleColor(ImGuiCol_Button, GetButtonBg());
        ImGui::PushStyleColor(ImGuiCol_ButtonHovered, GetCardBg());
        ImGui::PushStyleColor(ImGuiCol_ButtonActive, GetPanelBg());
        if (ImGui::Button(isOpen() ? "x" : "=", ImVec2(48, 32))) {
            if (isOpen()) {
                setOpen(false);
                m_openTime = -1.f;
            } else {
                setOpen(true);
                m_openTime = ImGui::GetTime();
            }
        }
        ImGui::PopStyleColor(3);
        ImGui::PopStyleVar();
        ImGui::End();
    }

    void drawSidebar() {
        ImGui::BeginChild("##left_panel", ImVec2(kLeftWidth, 0), false,
                          ImGuiWindowFlags_NoScrollbar | ImGuiWindowFlags_NoScrollWithMouse);

        ImGui::Dummy(ImVec2(0, 14));
        ImGui::SetCursorPosX(15.0f);
        DrawSidebarHeader(kLeftWidth - 30.0f);
        ImGui::Dummy(ImVec2(0, 14));

        const char* names[] = { "Player", "Visuals", "World", "Setting", "Server" };
        for (int i = 0; i < IM_ARRAYSIZE(names); ++i) {
            ImGui::SetCursorPosX(15.0f);
            if (DrawSidebarTab(names[i], m_tab == i, kLeftWidth - 30.0f, 60.0f)) {
                m_tab = i;
                m_subTab = 0;
                m_anim = 0.f;
            }
            ImGui::Dummy(ImVec2(0, 2));
        }

        float accountH = 70.0f;
        float avail = ImGui::GetContentRegionAvail().y;
        if (avail > accountH + 18.0f)
            ImGui::Dummy(ImVec2(0, avail - accountH - 18.0f));

        ImGui::SetCursorPosX(15.0f);
        DrawAccountCard(kLeftWidth - 30.0f, accountH);
        ImGui::EndChild();
    }

    bool subTab(const char* label, bool selected, int total, int index) {
        (void)index;
        float spacing = 8.0f;
        float avail = ImGui::GetContentRegionAvail().x;
        float width = (avail - spacing * (total - 1)) / (float)std::max(total, 1);

        ImGui::PushID(label);
        ImVec2 min = ImGui::GetCursorScreenPos();
        bool pressed = ImGui::InvisibleButton("##st", ImVec2(width, 42.0f));
        ImVec2 max = min + ImVec2(width, 42.0f);
        ImDrawList* draw = ImGui::GetWindowDrawList();

        draw->AddRectFilled(min, max,
            ImGui::ColorConvertFloat4ToU32(selected ? GetCardBg() : GetButtonBg()), 10.0f);
        draw->AddRect(min, max,
            ImGui::ColorConvertFloat4ToU32(GetBorder()), 10.0f, 0, 1.0f);

        ImVec2 ts = ImGui::CalcTextSize(label);
        draw->AddText(min + ImVec2((width - ts.x) * 0.5f, (42.0f - ts.y) * 0.5f),
                      ImGui::ColorConvertFloat4ToU32(kTextColor), label);
        if (selected) {
            draw->AddRectFilled(ImVec2(min.x + 12, max.y - 5),
                                ImVec2(max.x - 12, max.y - 2),
                                ImGui::ColorConvertFloat4ToU32(GetAccent()), 2.0f);
        }
        ImGui::PopID();
        return pressed;
    }

    void groupBox(int page, int subpage, float height) {
        float w = ImGui::GetContentRegionAvail().x;
    
        ImGui::PushStyleColor(ImGuiCol_ChildBg, GetCardBg());
        ImGui::PushStyleColor(ImGuiCol_Border, GetBorder());
        ImGui::PushStyleVar(ImGuiStyleVar_ChildRounding, 15.0f);
        ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(18, 18));
    
        ImGui::BeginChild("##gb", ImVec2(w, height), true);
        ModuleManager::drawPage(page, subpage);
        ImGui::EndChild();
    
        ImGui::PopStyleVar(2);
        ImGui::PopStyleColor(2);
        ImGui::Dummy(ImVec2(0, 8));
    }

    void drawSubTabs(const char* const* names, int count) {
        for (int i = 0; i < count; ++i) {
            if (i > 0) ImGui::SameLine();
            if (subTab(names[i], m_subTab == i, count, i)) m_subTab = i;
        }
        ImGui::Dummy(ImVec2(0, 10));
    }

    void drawContent() {
        ImGui::BeginChild("##right_panel", ImVec2(0, 0), false,
                          ImGuiWindowFlags_NoScrollbar);

        ImGui::PushStyleVar(ImGuiStyleVar_Alpha, m_anim);
        m_anim = ImLerp(m_anim, 1.0f, 0.05f);

        ImGui::SetCursorPos(ImVec2(14.0f, 14.0f));

        switch (m_tab) {
            case 0: groupBox(0, 0, 1200); break;

            case 1: {
                const char* subs[] = { "Players", "World", "Lighting" };
                drawSubTabs(subs, IM_ARRAYSIZE(subs));
                if      (m_subTab == 0) groupBox(1, 0, 500);
                else if (m_subTab == 1) groupBox(1, 1, 450);
                else                    groupBox(1, 2, 800);
                break;
            }

            case 2: groupBox(2, 0, 450); break;

            case 3: {
                float w = ImGui::GetContentRegionAvail().x;
            
                ImGui::PushStyleColor(ImGuiCol_ChildBg, GetCardBg());
                ImGui::PushStyleColor(ImGuiCol_Border, GetBorder());
                ImGui::PushStyleVar(ImGuiStyleVar_ChildRounding, 15.0f);
                ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(18, 18));
            
                ImGui::BeginChild("##gb", ImVec2(w, 500), true);
            
                ImGui::PushStyleColor(ImGuiCol_Text, kTextColor);
                ImGui::TextUnformatted("Menu Settings");
                ImGui::PopStyleColor();
            
                // --- ДИНАМИЧЕСКИЙ ВЫБОР ТЕМЫ ---
                if (!activeTheme && !g_themes.empty()) activeTheme = g_themes[0]; // Защита от краша
            
                if (activeTheme) {
                    if (ImGui::BeginCombo("Theme", activeTheme->name.c_str())) {
                        for (size_t i = 0; i < g_themes.size(); ++i) {
                            bool is_selected = (activeTheme == g_themes[i]);
                            if (ImGui::Selectable(g_themes[i]->name.c_str(), is_selected)) {
                                activeTheme = g_themes[i];
                                
                                // Мгновенное обновление цветов (снимаем старые, ставим новые)
                                PopEternityStyle();
                                PushEternityStyle();
                            }
                            if (is_selected) ImGui::SetItemDefaultFocus();
                        }
                        ImGui::EndCombo();
                    }
                }
                // -------------------------------

                // кастомные кнопки активной темы (с коллбеками)
                if (activeTheme && !activeTheme->buttons.empty()) {
                    ImGui::Dummy(ImVec2(0, 4));
                    for (auto& tb : activeTheme->buttons) {
                        if (ImGui::Button(tb.label.c_str()) && tb.cb) tb.cb();
                    }
                }
            
                ImGui::Dummy(ImVec2(0, 10));
                ImGui::PushStyleColor(ImGuiCol_Text, kTextColor);
                ImGui::TextUnformatted("Notification Settings");
                ImGui::PopStyleColor();
            
                const char* modeItems[] = { "Stack", "Queue" };
                int cm = (NotificationManager::get().mode() == MODE_STACK) ? 0 : 1;
                if (ImGui::Combo("Mode", &cm, modeItems, IM_ARRAYSIZE(modeItems)))
                    NotificationManager::get().setMode(cm == 0 ? MODE_STACK : MODE_QUEUE);
            
                const char* posItems[] = { "Center", "Top Right" };
                int cp = (NotificationManager::get().position() == POS_CENTER) ? 0 : 1;
                if (ImGui::Combo("Position", &cp, posItems, IM_ARRAYSIZE(posItems)))
                    NotificationManager::get().setPosition(cp == 0 ? POS_CENTER : POS_TOP_RIGHT);

                ImGui::Checkbox("Sounds", &NotificationManager::get().playSounds);

                if (activeTheme) {
                    ImGui::Dummy(ImVec2(0, 2));
                    ImGui::ColorEdit4("Notify color", (float*)&activeTheme->notifNotify, ImGuiColorEditFlags_NoInputs);
                    ImGui::ColorEdit4("Warning color", (float*)&activeTheme->notifWarning, ImGuiColorEditFlags_NoInputs);
                    ImGui::ColorEdit4("Error color", (float*)&activeTheme->notifError, ImGuiColorEditFlags_NoInputs);
                    ImGui::ColorEdit4("Border color", (float*)&activeTheme->notifBorder, ImGuiColorEditFlags_NoInputs);

                    for (size_t bi = 0; bi < activeTheme->notifBg.size(); ++bi) {
                        ImGui::PushID((int)(100 + bi));
                        char bl[16];
                        snprintf(bl, sizeof bl, "Bg %d", (int)bi + 1);
                        ImGui::ColorEdit4(bl, (float*)&activeTheme->notifBg[bi], ImGuiColorEditFlags_NoInputs);
                        ImGui::PopID();
                    }
                    if (ImGui::Button("+ Bg"))
                        activeTheme->notifBg.push_back(ImVec4(0.20f, 0.20f, 0.20f, 0.97f));
                    ImGui::SameLine();
                    if (ImGui::Button("- Bg") && activeTheme->notifBg.size() > 1)
                        activeTheme->notifBg.pop_back();
                }
            
                ImGui::Dummy(ImVec2(0, 4));
                ConfigManager::get().drawConfigUI();

                ImGui::Dummy(ImVec2(0, 4));
                ModuleManager::drawPage(3, 0);
            
                ImGui::EndChild();
                ImGui::PopStyleVar(2);
                ImGui::PopStyleColor(2);
                ImGui::Dummy(ImVec2(0, 8));
                break;
            }

            case 4: groupBox(4, 0, 600); break;

            case 5: {
                const char* subs[] = { "Server", "Messages", "Rage" };
                drawSubTabs(subs, IM_ARRAYSIZE(subs));
                if      (m_subTab == 0) groupBox(5, 0, 300);
                else if (m_subTab == 1) groupBox(5, 1, 450);
                else                    groupBox(5, 2, 500);
                break;
            }

            case 6: groupBox(6, 0, 400); break;
        }

        ImGui::PopStyleVar();
        ImGui::EndChild();
    }

    float m_anim = 1.f;
    float m_openTime = -1.f;
    int m_tab = 0;
    int m_subTab = 0;

    static constexpr float kAnimDuration = 0.15f;
    static constexpr ImVec2 kFinalSize{1220.f, 700.f};
};

REGISTER_MENU(EternityMenu)
