#include "modules/misc/playerKicker.hpp"
#include "core/module_registry.hpp"
#include "game/gameFuncs.hpp"
#include "game/il2cpp_oop.hpp"
#include "Includes/log.h"

#include <imgui.h>

std::string_view playerKicker::name()     const noexcept { return "Player Kicker"; }
std::string_view playerKicker::category() const noexcept { return "Player"; }
int              playerKicker::page()     const noexcept { return 4; }

bool playerKicker::initApi() {
    if (apiReady) return true;
    if (!il2cpp_runtime_invoke) return false;

    IL2CPP::Class pn = IL2CPP::getClass("PhotonUnityNetworking", "Photon.Pun", "PhotonNetwork");
    if (!pn.valid()) {
        LOGE("playerKicker: PhotonNetwork class not found");
        return false;
    }

    miGetPlayerListOthers = pn.getMethod("get_PlayerListOthers", 0).get();
    miCloseConnection     = pn.getMethod("CloseConnection",     1).get();
    miDestroyAll     = pn.getMethod("DestroyAll",     0).get();
    if (!miGetPlayerListOthers || !miCloseConnection) {
        LOGE("playerKicker: methods missing (players=%p close=%p)",
             miGetPlayerListOthers, miCloseConnection);
        return false;
    }
    apiReady = true;
    LOGI("playerKicker: API ready");
    return true;
}

void playerKicker::kickAll() {
    if (!initApi()) return;
    IL2CPP::ensureAttached();

    IL2CPP::Method mGetList(miGetPlayerListOthers, nullptr);
    IL2CPP::Object raw = mGetList();
    if (!raw.valid()) return;

    IL2CPP::Array players(raw.get());
    if (!players.valid()) return;

    const uint32_t n = players.length();
    for (uint32_t i = 0; i < n; ++i) {
        IL2CPP::Object p = players.at(i);
        if (!p.valid()) continue;

        IL2CPP::Method mClose(miCloseConnection, nullptr);
        mClose(p);
        kickedCount++;
    }
}

void playerKicker::onEnable() {
    initApi();
}

void playerKicker::onDisable() {
    kickedCount.store(0);
    apiReady = false;
    miGetPlayerListOthers = nullptr;
    miCloseConnection     = nullptr;
}

void playerKicker::onTick() {
    kickAll();
}

void playerKicker::onRender() {
    bool en = isEnabled();
    if (ImGui::Checkbox("Auto Kick All", &en)) setEnabled(en);

    if (ImGui::Button("Kick All Now")) kickAll();

    ImGui::Text("Kicked: %d", kickedCount.load());
    if (!apiReady) {
        ImGui::TextColored(ImVec4(1, 0.4f, 0.4f, 1), "API not ready");
    }
}

REGISTER_MODULE(playerKicker)
