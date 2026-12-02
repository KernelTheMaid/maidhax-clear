#include "modules/misc/healthAdder.hpp"
#include "core/module.hpp"
#include "core/module_registry.hpp"
#include "Includes/log.h"
#include <imgui.h>
#include "ui/notifications/notification_manager.hpp"

std::string_view healthAdder::name() const noexcept { return "healthAdder"; }       // ← тело
std::string_view healthAdder::category() const noexcept { return "Misc"; }  // ← тело

int healthAdder::page() const noexcept {return 1;}

REGISTER_MODULE(healthAdder)
