#include "modules/misc/chatBypass.hpp"
#include "core/module.hpp"
#include "core/module_registry.hpp"
#include <imgui.h>

std::string_view chatBypass::name()     const noexcept { return "Chat Bypass"; }
std::string_view chatBypass::category() const noexcept { return "Misc"; }
int              chatBypass::page()     const noexcept { return 4; }

void chatBypass::onRender() {
    ImGui::TextWrapped(
        "Hooks LogTextManager::DisplayMessage and forces system=true, "
        "which removes the message length limit (used by chatSender).");
    bool en = isEnabled();
    if (ImGui::Checkbox("Enabled", &en)) setEnabled(en);
}

REGISTER_MODULE(chatBypass)

