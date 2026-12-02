#include "core/module.hpp"
#include "core/module_registry.hpp"
#include "Includes/log.h"
#include <imgui.h>
#include "ui/notifications/notification_manager.hpp"
#include "modules/misc/fpsUnlocker.hpp"
#include "game/il2cpp_oop.hpp"
std::string_view fpsUnlocker::name() const noexcept { return "fpsUnlocker"; }
std::string_view fpsUnlocker::category() const noexcept { return "Misc"; }
int fpsUnlocker::page() const noexcept {return 3;}


void fpsUnlocker::onEnable(){
  IL2CPP::Class app = IL2CPP::getClass("UnityEngine.CoreModule", "UnityEngine", "Application");
  IL2CPP::Method setfps = app.getMethod("set_targetFrameRate", 1);
  setfps.invoke();
  
}

REGISTER_MODULE(fpsUnlocker)
