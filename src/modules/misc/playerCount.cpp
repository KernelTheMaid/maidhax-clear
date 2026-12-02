#include "core/module.hpp"
#include "core/module_registry.hpp"
#include "Includes/log.h"
#include <imgui.h>
#include "ui/notifications/notification_manager.hpp"
#include "modules/misc/playerCount.hpp"
#include "game/gameFuncs.hpp"
std::string_view playerCount::name() const noexcept { return "playerCount"; }
std::string_view playerCount::category() const noexcept { return "Misc"; }

void playerCount::onRender() {                    
    if(ImGui::Button("Count")){
        std::vector<void*> players = ArrayToVector(PlayerList());
        
        NotificationManager::get().add("Size of players - " + std::to_string(players.size()));
        
    }
    ImGui::SameLine();
    if(ImGui::Button("Random Player")){
        std::vector<void*> players = ArrayToVector(PlayerList());
       NotificationManager::get().add(Il2CppStringToUtf8(get_playernick(*select_randomly(players.begin(), players.end()))));
    }
}

REGISTER_MODULE(playerCount)
