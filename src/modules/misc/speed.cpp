#include "modules/misc/speed.hpp"
#include "core/module.hpp"
#include "core/module_registry.hpp"
#include "Includes/log.h"
#include <imgui.h>
#include "ui/notifications/notification_manager.hpp"
#include "game/gameFuncs.hpp"

std::string_view speedHack::name() const noexcept { return "Speed Hack"; }  
std::string_view speedHack::category() const noexcept { return "Misc"; }  

int speedHack::page() const noexcept {return 4;}


void speedHack::onRender() {                                    
    ImGui::SliderFloat("Notify on block", &v, 1.f, 10.f);
}

void speedHack::onTick() {                                    
    set_timescale(v);
}

void speedHack::onDisable() {                                    
    set_timescale(1.f);
}

REGISTER_MODULE(speedHack)
