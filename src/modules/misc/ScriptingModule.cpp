#include "core/module.hpp"
#include "core/module_registry.hpp"
#include "Includes/log.h"
#include <imgui.h>
#include "ui/notifications/notification_manager.hpp"
#include "script/script_engine.hpp"

class ScriptingModule : public Module {
    std::string_view name() const noexcept override { return "Scripting"; }
    std::string_view category() const noexcept override { return "Misc"; }
    void onEnable() override {
        if (!script::ensureScriptsDir()) {
            NotificationManager::get().add("Scripts dir failed", ERROR);
            return;
        }
        int n = script::runAllScripts();
        NotificationManager::get().add("Scripts: " + std::to_string(n) + " loaded");
    }
    void onRender() override {
        if (ImGui::Button("Reload scripts")) {
            script::hotReload();
        }
        if (ImGui::Button("Open scripts folder")) {
            // можно через JNI: Intent(Intent.ACTION_VIEW) на file:// или просто напомнить путь
            NotificationManager::get().add(std::string("Path: ") + "/storage/emulated/0/Android/data/com.catsbit.sandbox3d/files/scripts/");
        }
    }
};


REGISTER_MODULE(ScriptingModule)
