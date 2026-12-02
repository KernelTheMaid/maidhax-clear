#include "modules/misc/god.hpp"
#include "core/module.hpp"
#include "core/module_registry.hpp"
#include "Includes/log.h"
#include <imgui.h>
#include "ui/notifications/notification_manager.hpp"

std::string_view God::name() const noexcept { return "God"; }      
std::string_view God::category() const noexcept { return "Misc"; }  

int God::page() const noexcept {return 1;}


void God::onRender() {                                   
    ImGui::Checkbox("Notify on block", &notifyOnBlock);
}

REGISTER_MODULE(God)
