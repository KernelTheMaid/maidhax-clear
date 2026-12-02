#include "core/module.hpp"
#include "core/module_registry.hpp"
#include "Includes/log.h"
#include "Includes/utils.h"
#include <imgui.h>
#include "ui/notifications/notification_manager.hpp"
#include "modules/misc/playerSelect.hpp"
#include "game/gameFuncs.hpp"

std::string_view playerSelect::name() const noexcept { return "Player Select"; }
std::string_view playerSelect::category() const noexcept { return "Misc"; }
int playerSelect::page() const noexcept {return 4;}

void playerSelect::refresh() {
    cachedPlayers = ArrayToVector(PlayerList());
    cachedNicks.clear();
    cachedNicks.reserve(cachedPlayers.size());

    for (void* p : cachedPlayers) {
        std::string nick;
        if (p) {
            auto* s = get_playernick(p);
            if (s) nick = Il2CppStringToUtf8(s);
        }
        cachedNicks.push_back(nick.empty() ? "<no name>" : nick);
    }

    if (selectedIndex >= (int)cachedNicks.size())
        selectedIndex = -1;
}

void playerSelect::onRender() {
    if (cachedPlayers.empty()) {
        refresh();
    }

    if (ImGui::Button("Refresh")) {
        refresh();
    }
    ImGui::SameLine();
    ImGui::Text("Players: %d", (int)cachedPlayers.size());

    const char* preview =
        (selectedIndex >= 0 && selectedIndex < (int)cachedNicks.size())
            ? cachedNicks[selectedIndex].c_str()
            : "<select player>";

    if (ImGui::BeginCombo("##players", preview)) {
        for (int i = 0; i < (int)cachedNicks.size(); ++i) {
            const bool isSel = (i == selectedIndex);
            if (ImGui::Selectable(cachedNicks[i].c_str(), isSel))
                selectedIndex = i;
            if (isSel) ImGui::SetItemDefaultFocus();
        }
        ImGui::EndCombo();
    }

    if (selectedIndex < 0 || selectedIndex >= (int)cachedPlayers.size())
        return;

    void* target = cachedPlayers[selectedIndex];
    ImGui::Text("Selected: %s", cachedNicks[selectedIndex].c_str());

    if (ImGui::Button("Set my nick to selected")) {
        if (!get_localServerPlayer()) {
            NotificationManager::get().add("Local player not found");
            return;
        }
        if (!target) {
            NotificationManager::get().add("Target player is null");
            return;
        }
        auto* targetNick = get_playernick(target);
        if (!targetNick) {
            NotificationManager::get().add("Could not read target nick");
            return;
        }

        std::string nick = Il2CppStringToUtf8(targetNick);
        set_nick(monoStringfy(nick));
        NotificationManager::get().add("Nick set to: " + nick);
    }
}

REGISTER_MODULE(playerSelect)
