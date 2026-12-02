#include "modules/misc/zombieSpawner.hpp"
#include "ui/notifications/notification_manager.hpp"
#include "game/gameFuncs.hpp"
#include "Includes/log.h"
#include "Includes/utils.h"
#include <imgui.h>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <ctime>
#include <algorithm>
#include "core/module_registry.hpp"

std::string_view zombieSpawner::name()     const noexcept { return "zombieSpawner"; }
std::string_view zombieSpawner::category() const noexcept { return "Misc"; }
int              zombieSpawner::page()     const noexcept { return 4; }

namespace {

constexpr uintptr_t kMgrRunningOffset    = 0x30;
constexpr uintptr_t kMgrAliveOffset      = 0x28;
constexpr uintptr_t kMgrTanksOffset      = 0x2C;
constexpr uintptr_t kHealthManagerOff    = 0x58;
constexpr uintptr_t kGameEnginePlayerOff = 0x108;
constexpr uintptr_t kMgrReadableMin      = 0x58;
constexpr uint64_t  kSpawnIntervalMs     = 350;
constexpr int       kMaxBatch            = 50;
constexpr float     kPi                  = 3.14159265358979323846f;

constexpr const char* kTypeNames[3] = { "Common", "Runner", "Tank" };

inline void* methodAddr(void* mi) {
    return mi ? *reinterpret_cast<void**>(mi) : nullptr;
}

void ensureCurrentThreadAttached() {
    static thread_local bool attached = false;
    if (attached) return;
    if (!il2cpp_thread_attach || !il2cpp_domain_get) return;
    void* domain = il2cpp_domain_get();
    if (!domain) return;
    il2cpp_thread_attach(domain);
    attached = true;
}

} // namespace

// =====================================================================
// Безопасное чтение
// =====================================================================
bool zombieSpawner::isReadable(uintptr_t addr, size_t len) {
    if (addr == 0 || len == 0) return false;
    FILE* f = fopen("/proc/self/maps", "r");
    if (!f) return false;
    char line[512];
    bool ok = false;
    while (fgets(line, sizeof(line), f)) {
        unsigned long start = 0, end = 0;
        char perms[8] = {0};
        if (sscanf(line, "%lx-%lx %7s", &start, &end, perms) == 3) {
            if (addr >= (uintptr_t)start &&
                addr + len <= (uintptr_t)end &&
                perms[0] == 'r') { ok = true; break; }
        }
    }
    fclose(f);
    return ok;
}

bool zombieSpawner::isReadableObject(void* p, uintptr_t minBytes) {
    if (!p) return false;
    uintptr_t a = (uintptr_t)p;
    size_t need = minBytes < 0x10 ? 0x10 : (size_t)minBytes;
    if (!isReadable(a, need)) return false;
    void* klass = *reinterpret_cast<void**>(p);
    return klass != nullptr;
}

uint64_t zombieSpawner::nowMs() {
    struct timespec ts;
    clock_gettime(CLOCK_MONOTONIC, &ts);
    return (uint64_t)ts.tv_sec * 1000ull + (uint64_t)ts.tv_nsec / 1000000ull;
}

// =====================================================================
// initApi
// =====================================================================
bool zombieSpawner::initApi() {
    if (apiReady) return true;
    if (!il2cpp_domain_get || !il2cpp_domain_assembly_open ||
        !il2cpp_assembly_get_image || !il2cpp_class_from_name ||
        !il2cpp_class_get_method_from_name) {
        LOGE("zombieSpawner: il2cpp-api not ready");
        return false;
    }
    if (!il2cpp_runtime_invoke) {
        LOGE("zombieSpawner: il2cpp_runtime_invoke NOT RESOLVED");
        NotificationManager::get().add("ZM: il2cpp_runtime_invoke не резолвится");
    }

    void* domain = il2cpp_domain_get();
    if (!domain) { LOGE("zombieSpawner: no domain"); return false; }
    if (il2cpp_thread_attach) il2cpp_thread_attach(domain);

    auto openImage = [&](const char* n) -> void* {
        void* a = il2cpp_domain_assembly_open(domain, n);
        return a ? il2cpp_assembly_get_image(a) : nullptr;
    };

    void* punImage  = openImage("PhotonUnityNetworking");
    void* gameImage = openImage("Assembly-CSharp");
    void* coreImage = openImage("UnityEngine.CoreModule");
    if (!punImage || !gameImage || !coreImage) {
        LOGE("zombieSpawner: images missing pun=%p game=%p core=%p",
             punImage, gameImage, coreImage);
        return false;
    }

    photonNetworkClass = il2cpp_class_from_name(punImage,  "Photon.Pun",      "PhotonNetwork");
    zombieManagerClass = il2cpp_class_from_name(gameImage, "Sandbox3D.Modes", "ZombieManager");
    zombieHealthClass  = il2cpp_class_from_name(gameImage, "Sandbox3D.Modes", "ZombieHealth");
    gameObjectClass    = il2cpp_class_from_name(coreImage, "UnityEngine",     "GameObject");
    transformClass     = il2cpp_class_from_name(coreImage, "UnityEngine",     "Transform");

    if (!photonNetworkClass || !zombieManagerClass || !zombieHealthClass ||
        !gameObjectClass || !transformClass) {
        LOGE("zombieSpawner: classes missing");
        return false;
    }

    instantiateMethod        = il2cpp_class_get_method_from_name(photonNetworkClass, "Instantiate", 5);
    managerCreateMethod      = il2cpp_class_get_method_from_name(zombieManagerClass, "Create", 0);
    managerGetInstanceMethod = il2cpp_class_get_method_from_name(zombieManagerClass, "get_Instance", 0);
    getComponentMethod       = il2cpp_class_get_method_from_name(gameObjectClass, "GetComponent", 1);
    getTransformMethod       = il2cpp_class_get_method_from_name(transformClass, "get_transform", 0);
    transformGetPosInjected  = il2cpp_class_get_method_from_name(transformClass, "get_position_Injected", 1);
    transformGetRotInjected  = il2cpp_class_get_method_from_name(transformClass, "get_rotation_Injected", 1);

    if (!instantiateMethod) {
        LOGE("zombieSpawner: PhotonNetwork.Instantiate(5) not found");
        return false;
    }

    zombieHealthTypeObject = findTypeObject(zombieHealthClass);
    apiReady = true;
    LOGI("zombieSpawner: API ready (instantiate=%p create=%p getInst=%p)",
         instantiateMethod, managerCreateMethod, managerGetInstanceMethod);
    return true;
}

void* zombieSpawner::findTypeObject(void* klass) {
    if (!klass || !il2cpp_class_get_type || !il2cpp_type_get_object) return nullptr;
    void* t = il2cpp_class_get_type(klass);
    return t ? il2cpp_type_get_object(t) : nullptr;
}

// =====================================================================
// GameEngine через get_Instance() — без хука onGameEngineUpdate
// =====================================================================
void* zombieSpawner::getGameEngine() {
    if (gameEngineCache && isReadableObject(gameEngineCache, kGameEnginePlayerOff + 8))
        return gameEngineCache;
    gameEngineCache = nullptr;

    if (!il2cpp_domain_get || !il2cpp_domain_assembly_open || !il2cpp_assembly_get_image ||
        !il2cpp_class_from_name || !il2cpp_class_get_method_from_name || !il2cpp_runtime_invoke)
        return nullptr;

    void* domain = il2cpp_domain_get();
    if (!domain) return nullptr;
    if (il2cpp_thread_attach) il2cpp_thread_attach(domain);

    void* a   = il2cpp_domain_assembly_open(domain, "Assembly-CSharp");
    void* img = a ? il2cpp_assembly_get_image(a) : nullptr;
    if (!img) return nullptr;

    static const char* nsList[] = { "", "Sandbox3D", "Sandbox3D.Game", "Sandbox3D.Core", "Sandbox3D.Modes" };
    for (const char* ns : nsList) {
        void* cls = il2cpp_class_from_name(img, ns, "GameEngine");
        if (!cls) continue;

        void* mi = il2cpp_class_get_method_from_name(cls, "get_Instance", 0);
        if (!mi) continue;

        void* exc  = nullptr;
        void* inst = il2cpp_runtime_invoke(mi, nullptr, nullptr, &exc);
        if (exc || !inst) continue;
        if (!isReadableObject(inst, kGameEnginePlayerOff + 8)) continue;

        gameEngineCache = inst;
        LOGI("zombieSpawner: GameEngine found in ns='%s' -> %p", ns, inst);
        return inst;
    }
    return nullptr;
}

// =====================================================================
// ZombieManager
// =====================================================================
void zombieSpawner::setManagerRunningFalse(void* mgr) {
    if (!mgr) return;
    uintptr_t a = (uintptr_t)mgr + kMgrRunningOffset;
    if (isReadable(a, 1)) {
        uint8_t* p = reinterpret_cast<uint8_t*>(a);
        if (*p != 0) *p = 0;
    }
}

void* zombieSpawner::ensureManager() {
    ensureCurrentThreadAttached();
    if (zm && isReadableObject(zm, kMgrReadableMin)) return zm;
    zm = nullptr;

    if (managerGetInstanceMethod && il2cpp_runtime_invoke) {
        void* exc  = nullptr;
        void* inst = il2cpp_runtime_invoke(managerGetInstanceMethod, nullptr, nullptr, &exc);
        if (!exc && inst && isReadableObject(inst, kMgrReadableMin)) {
            zm = inst;
            setManagerRunningFalse(zm);
            NotificationManager::get().add("ZM: получен через get_Instance()");
            return zm;
        }
    }

    if (managerCreateMethod && il2cpp_runtime_invoke) {
        void* exc  = nullptr;
        void* made = il2cpp_runtime_invoke(managerCreateMethod, nullptr, nullptr, &exc);
        if (exc) {
            LOGE("zombieSpawner: Create() threw managed exception");
            NotificationManager::get().add("ZM: Create() бросил исключение");
            return nullptr;
        }
        if (made && isReadableObject(made, kMgrReadableMin)) {
            zm = made;
            setManagerRunningFalse(zm);
            NotificationManager::get().add("ZM: создан через Create()");
            return zm;
        }
        NotificationManager::get().add("ZM: Create() вернул null");
    }
    return nullptr;
}

// =====================================================================
// object[] { boxed(int) }
// =====================================================================
void* zombieSpawner::makeInstantiationData(int typeId) {
    if (!il2cpp_get_corlib || !il2cpp_array_new || !il2cpp_value_box) return nullptr;
    void* corlib = il2cpp_get_corlib();
    if (!corlib) return nullptr;
    
        void* int32Class  = il2cpp_class_from_name(corlib, "System", "Int32");
        void* objectClass = il2cpp_class_from_name(corlib, "System", "Object");
        if (!int32Class || !objectClass) return nullptr;
    
        void* arr = il2cpp_array_new(objectClass, 1);
        if (!arr) return nullptr;
    
        int32_t local = typeId;
        void* boxed   = il2cpp_value_box(int32Class, &local);
        if (!boxed) return nullptr;
    
        void** elems = reinterpret_cast<void**>(reinterpret_cast<uintptr_t>(arr) + kArrayFirstItemOffset);
        elems[0] = boxed;
        return arr;
    }
    
    void* zombieSpawner::instantiateZombie(const char* prefab, Vector3 pos,
                                           Quaternion rot, uint8_t group, void* data) {
        if (!instantiateMethod) return nullptr;
        void* fnPtr = methodAddr(instantiateMethod);
        if (!fnPtr) return nullptr;
    
        void* prefabStr = monoStringfy(prefab);
        if (!prefabStr) { LOGE("zombieSpawner: string \"%s\" failed", prefab); return nullptr; }
    
        using InstantiateFn = void* (*)(void*, Vector3, Quaternion, uint8_t, void*, void*);
        auto fn = reinterpret_cast<InstantiateFn>(fnPtr);
        void* result = fn(prefabStr, pos, rot, group, data, instantiateMethod);
    
        LOGI("zombieSpawner: Instantiate(\"%s\") -> %p", prefab, result);
        return result;
    }
    
    bool zombieSpawner::readPlayerPose(void* player, Vector3& outPos, Quaternion& outRot) {
        if (!player || !getTransformMethod || !transformGetPosInjected || !transformGetRotInjected)
            return false;
    
        using GetTransformFn = void* (*)(void*, void*);
        auto getTr = reinterpret_cast<GetTransformFn>(methodAddr(getTransformMethod));
        if (!getTr) return false;
    
        void* transform = getTr(player, getTransformMethod);
        if (!transform) return false;
    
        using GetPosFn = void (*)(void*, Vector3*, void*);
        using GetRotFn = void (*)(void*, Quaternion*, void*);
        auto getPos = reinterpret_cast<GetPosFn>(methodAddr(transformGetPosInjected));
        auto getRot = reinterpret_cast<GetRotFn>(methodAddr(transformGetRotInjected));
        if (!getPos || !getRot) return false;
    
        outPos = {};
        outRot = {};
        getPos(transform, &outPos, transformGetPosInjected);
        getRot(transform, &outRot, transformGetRotInjected);
    
        if (!std::isfinite(outPos.x) || !std::isfinite(outPos.y) || !std::isfinite(outPos.z)) return false;
        if (!std::isfinite(outRot.x) || !std::isfinite(outRot.y) ||
            !std::isfinite(outRot.z) || !std::isfinite(outRot.w)) return false;
        return true;
    }
    
    void zombieSpawner::setupSpawnedZombie(void* gameObject, int typeId) {
        if (!zm || !gameObject || !getComponentMethod || !zombieHealthTypeObject) return;
    
        using GetCompFn = void* (*)(void*, void*, void*);
        auto getComp = reinterpret_cast<GetCompFn>(methodAddr(getComponentMethod));
        if (!getComp) return;
    
        void* health = getComp(gameObject, zombieHealthTypeObject, getComponentMethod);
        if (health && isReadableObject(health)) {
            uintptr_t slot = (uintptr_t)health + kHealthManagerOff;
            if (isReadable(slot, sizeof(void*)))
                *reinterpret_cast<void**>(slot) = zm;
        }
    
        uintptr_t aliveAddr = (uintptr_t)zm + kMgrAliveOffset;
        if (isReadable(aliveAddr, sizeof(int32_t))) {
            int32_t* alive = reinterpret_cast<int32_t*>(aliveAddr);
            *alive += 1;
            if (typeId == 2) {
                uintptr_t tanksAddr = (uintptr_t)zm + kMgrTanksOffset;
                if (isReadable(tanksAddr, sizeof(int32_t)))
                    *reinterpret_cast<int32_t*>(tanksAddr) += 1;
            }
        }
    }
    
    // =====================================================================
    // Lifecycle
    // =====================================================================
    void zombieSpawner::onEnable() {
        initApi();
    }
    
    void zombieSpawner::onDisable() {
        apiReady               = false;
        photonNetworkClass     = nullptr;
        zombieManagerClass     = nullptr;
        zombieHealthClass      = nullptr;
        gameObjectClass        = nullptr;
        transformClass         = nullptr;
        instantiateMethod      = nullptr;
        managerCreateMethod    = nullptr;
        managerGetInstanceMethod = nullptr;
        getComponentMethod     = nullptr;
        getTransformMethod     = nullptr;
        transformGetPosInjected= nullptr;
        transformGetRotInjected= nullptr;
        zombieHealthTypeObject = nullptr;
    
        zm              = nullptr;
        currentPlayer   = nullptr;
        gameEngineCache = nullptr;
    
        needManagerInit.store(false);
        pendingSpawns.clear();
        lastSpawnTickMs = 0;
    }
    
    // =====================================================================
    // Tick (фреймворк зовёт только когда модуль включён)
    // =====================================================================
    void zombieSpawner::onTick() {
        if (!initApi()) return;
        ensureCurrentThreadAttached();
    
        // Кэш player
        if (void* ge = getGameEngine()) {
            uintptr_t a = (uintptr_t)ge + kGameEnginePlayerOff;
            if (isReadable(a, sizeof(void*))) {
                void* p = *reinterpret_cast<void**>(a);
                if (p && isReadableObject(p, 0x20)) currentPlayer = p;
            }
        }
    
        // Запрос на создание manager
        if (needManagerInit.load()) {
            if (ensureManager()) needManagerInit.store(false);
        }
    
        // Спавн-очередь
        if (pendingSpawns.empty()) return;
    
        uint64_t now = nowMs();
        if (now - lastSpawnTickMs < kSpawnIntervalMs) return;
    
        if (!zm || !isReadableObject(zm, kMgrReadableMin)) return;
        if (!currentPlayer || !isReadableObject(currentPlayer, 0x20)) return;
    
        Vector3 pos{}; Quaternion rot{};
        if (!readPlayerPose(currentPlayer, pos, rot)) return;
    
        lastSpawnTickMs = now;
    
        auto& batch = pendingSpawns.front();
    
        const int i            = batch.spawned;
        const int slotsPerRing = 12;
        int ring  = i / slotsPerRing;
        int slot  = i % slotsPerRing;
        int slotsThisRing = std::min(slotsPerRing,
                                     std::max(1, batch.total - ring * slotsPerRing));
        float angle  = (kPi * 2.0f * (float)slot / (float)slotsThisRing)
                     + (float)(ring % 2) * 0.22f;
        float radius = 4.0f + (float)ring * 2.6f;
    
        Vector3 spawnPos = {
            pos.x + std::cos(angle) * radius,
            pos.y + 0.3f,
            pos.z + std::sin(angle) * radius
        };
    
        void* data = makeInstantiationData(batch.typeId);
        if (!data) {
            NotificationManager::get().add("ZM: не удалось собрать object[]");
            return;
        }
    
        void* zombie = instantiateZombie("Zombie", spawnPos, rot, 0, data);
        if (!zombie) {
            NotificationManager::get().add("ZM: Instantiate вернул null");
            return;
        }
    
        setupSpawnedZombie(zombie, batch.typeId);
        batch.spawned += 1;
        totalSpawnedLifetime.fetch_add(1);
    
        char line[128];
        snprintf(line, sizeof(line), "Зомби: %s (%d/%d)",
                 kTypeNames[batch.typeId], batch.spawned, batch.total);
        NotificationManager::get().add(line);
    
        if (batch.spawned >= batch.total) {
            char done[128];
            snprintf(done, sizeof(done), "Пакет завершён: %s x%d",
                     kTypeNames[batch.typeId], batch.total);
            NotificationManager::get().add(done);
            pendingSpawns.erase(pendingSpawns.begin());
        }
    }
    
    // =====================================================================
    // UI
    // =====================================================================
    void zombieSpawner::onRender() {
        bool en = isEnabled();
        if (ImGui::Checkbox("Enable Spawner", &en)) setEnabled(en);
    
        if (!isEnabled()) {
            ImGui::TextDisabled("Включите модуль для спавна");
            return;
        }
    
        if (!apiReady) {
            ImGui::TextColored(ImVec4(1.0f, 0.6f, 0.2f, 1.0f),
                               "API не готово — включи режим Zombie один раз");
            return;
        }
    
        ImGui::Combo("Тип", &selectedTypeId, kTypeNames, 3);
        ImGui::InputInt("Количество", &requestedCount);
        if (requestedCount < 1)         requestedCount = 1;
        if (requestedCount > kMaxBatch) requestedCount = kMaxBatch;
    
        if (ImGui::Button("Спавн")) {
            needManagerInit.store(true);
            pendingSpawns.push_back({selectedTypeId, requestedCount, 0});
            char msg[128];
            snprintf(msg, sizeof(msg), "Очередь: %s x%d",
                     kTypeNames[selectedTypeId], requestedCount);
            NotificationManager::get().add(msg);
        }
        ImGui::SameLine();
        if (ImGui::Button("Создать ZM")) {
            needManagerInit.store(true);
            NotificationManager::get().add("ZM: запрос поставлен в очередь");
        }
        ImGui::SameLine();
        if (ImGui::Button("Очистить")) pendingSpawns.clear();
    
        ImGui::Separator();
        ImGui::Text("В очереди: %zu", pendingSpawns.size());
        if (!pendingSpawns.empty()) {
            auto& b = pendingSpawns.front();
            ImGui::Text("Текущий: %s %d/%d", kTypeNames[b.typeId], b.spawned, b.total);
        }
        ImGui::Text("Всего за сессию: %d", totalSpawnedLifetime.load());
        ImGui::Text("ZM: %p", zm);
        ImGui::Text("Player: %p", currentPlayer);
        ImGui::Text("Engine: %p", gameEngineCache);
        ImGui::Text("needManagerInit: %d", needManagerInit.load());
    }
    
    REGISTER_MODULE(zombieSpawner);
