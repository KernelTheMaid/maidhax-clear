#pragma once
#include "core/module.hpp"
#include "Includes/Vectors.hpp"
#include <string>
#include <vector>
#include <atomic>
#include <cstdint>

class zombieSpawner : public Module {
public:
    std::string_view name()     const noexcept override;
    std::string_view category() const noexcept override;
    int              page()     const noexcept override;

    void onEnable()  override;
    void onDisable() override;
    void onTick()    override;
    void onRender()  override;

private:
    // ---- UI state ----
    int   selectedTypeId = 0;
    int   requestedCount = 1;

    // ---- Runtime ----
    void* zm                = nullptr;
    void* currentPlayer     = nullptr;
    void* gameEngineCache   = nullptr;
    std::atomic<bool> needManagerInit{false};

    struct SpawnRequest { int typeId; int total; int spawned; };
    std::vector<SpawnRequest> pendingSpawns;
    uint64_t lastSpawnTickMs = 0;
    std::atomic<int> totalSpawnedLifetime{0};

    // ---- API ----
    bool apiReady = false;
    bool initApi();

    void* photonNetworkClass       = nullptr;
    void* zombieManagerClass       = nullptr;
    void* zombieHealthClass        = nullptr;
    void* gameObjectClass          = nullptr;
    void* transformClass           = nullptr;

    void* instantiateMethod        = nullptr;
    void* managerCreateMethod      = nullptr;
    void* managerGetInstanceMethod = nullptr;
    void* getComponentMethod       = nullptr;
    void* getTransformMethod       = nullptr;
    void* transformGetPosInjected  = nullptr;
    void* transformGetRotInjected  = nullptr;

    void* zombieHealthTypeObject   = nullptr;

    // ---- Helpers ----
    void* getGameEngine();
    void* ensureManager();
    void  setManagerRunningFalse(void* mgr);
    void* makeInstantiationData(int typeId);
    void* instantiateZombie(const char* prefab, Vector3 pos, Quaternion rot,
                            uint8_t group, void* data);
    bool  readPlayerPose(void* player, Vector3& outPos, Quaternion& outRot);
    void  setupSpawnedZombie(void* gameObject, int typeId);
    void* findTypeObject(void* klass);

    static bool isReadable(uintptr_t addr, size_t len);
    static bool isReadableObject(void* p, uintptr_t minBytes = 0x10);
    static uint64_t nowMs();
};
