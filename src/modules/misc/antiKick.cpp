#include "core/module.hpp"
#include "core/module_registry.hpp"
#include "Includes/log.h"
#include <imgui.h>
#include "ui/notifications/notification_manager.hpp"
#include "modules/misc/antiKick.hpp"

std::string_view AntiKick::name() const noexcept { return "AntiKick"; }
std::string_view AntiKick::category() const noexcept { return "Misc"; }
int AntiKick::page() const noexcept {return 3;}

void AntiKick::onRender() {                    
    ImGui::Checkbox("Notify on Kick", &notifyOnKick);
}

REGISTER_MODULE(AntiKick)
