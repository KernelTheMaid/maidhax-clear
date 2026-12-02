#include "modules/misc/esp.hpp"
#include "core/module.hpp"
#include "core/module_registry.hpp"
#include "Includes/log.h"
#include <imgui.h>
#include <algorithm>
#include "ui/notifications/notification_manager.hpp"
#include "game/gameFuncs.hpp"

std::string_view esp::name() const noexcept { return "Esp"; }       // ← тело
std::string_view esp::category() const noexcept { return "Misc"; }  // ← тело

int esp::page() const noexcept {return 1;}

namespace {

// Адрес всё ещё живой игрок?
// 1) объект не уничтожен Unity (m_CachedPtr по +0x10 не обнулён);
// 2) класс по этому адресу — всё ещё класс игрока (память не переиспользована).
bool isPlayerAlive(void* p) {
    if (!p) return false;
    if (!isMemoryReadable((uintptr_t)p, 0x18)) return false;

    void* cachedPtr = *(void**)((uintptr_t)p + 0x10);
    if (!cachedPtr) return false;

    void* expected = playerComponentKlass.load(std::memory_order_acquire);
    if (expected) {
        void* klass = *(void**)p;
        if (klass != expected) return false;
    }
    return true;
}

} // namespace

void esp::onDrawList(ImDrawList* dl) {
    ImGuiIO& io = ImGui::GetIO();
    ImVec2 center{io.DisplaySize.x/2.f, io.DisplaySize.y/2.f};

    // Копируем список под мьютексом — быстро и безопасно
    std::vector<void*> currentPlayers;
    {
        std::lock_guard<std::mutex> lock(playersMutex);
        currentPlayers = players;
    }

    for(void* p : currentPlayers){
        if (!isPlayerAlive(p)) continue;

        void* t = get_Transform(p);
        if(!t) continue;

        // Проверка Transform на валидность (тоже может быть уничтожен)
        void* tCachedPtr = *(void**)((uintptr_t)t + 0x10);
        if (!tCachedPtr) continue;

        Vector3 pos = get_pos(t);
        Vector3 screenPos = W2Sp(get_curCamera(), pos);

        if (screenPos.z < 0.0f) continue;

        float finalY = io.DisplaySize.y - screenPos.y;
        ImVec2 finalPos{screenPos.x, finalY};

        dl->AddLine(center, finalPos, IM_COL32(255, 0, 0, 255));
    }

    // Список НЕ чистим целиком — он персистентный, иначе ESP мигает, пока
    // хук заново не наполнит его. Убираем только мёртвые объекты и адреса,
    // которые уже не игроки. Хук при этом продолжает добавлять новых.
    {
        std::lock_guard<std::mutex> lock(playersMutex);
        players.erase(std::remove_if(players.begin(), players.end(),
                                     [](void* p) { return !isPlayerAlive(p); }),
                      players.end());
    }
}

REGISTER_MODULE(esp)
