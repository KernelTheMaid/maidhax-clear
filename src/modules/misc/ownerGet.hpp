#pragma once
#include "core/module.hpp"
#include <atomic>
#include <cstdint>
#include <string>

class AutoOwner : public Module {
public:
    std::string_view name()     const noexcept override;
    std::string_view category() const noexcept override;
    int              page()     const noexcept override;

    void onEnable()  override;
    void onDisable() override;
    void onTick()    override;
    void onRender()  override;

private:
    bool apiReady = false;          // ← этой строки не хватало
    bool initApi();
    void resetState();

    // ---- Cached classes ----
    void* photonNetworkClass = nullptr;
    void* playerClass        = nullptr;
    void* roomClass          = nullptr;
    void* roomInfoClass      = nullptr;
    void* hashtableClass     = nullptr;
    void* authorityClass     = nullptr;

    // ---- Cached methods ----
    void* miGetInRoom               = nullptr;
    void* miGetCurrentRoom          = nullptr;
    void* miGetLocalPlayer          = nullptr;
    void* miGetIsMaster             = nullptr;
    void* miSetMaster               = nullptr;
    void* miPlayerGetUserId         = nullptr;
    void* miGetCustomProperties     = nullptr;
    void* miRoomSetCustomProperties = nullptr;
    void* miHashCtor                = nullptr;
    void* miHashSetItem             = nullptr;
    void* miHashGetItem             = nullptr;
    void* miGetHostUserId           = nullptr;
    void* miGetHostPresent          = nullptr;
    void* miGetLocalAuthority       = nullptr;

    // ---- Snapshot ----
    struct Snapshot {
        bool        inRoom         = false;
        void*       room           = nullptr;
        void*       player         = nullptr;
        std::string localId;
        std::string hostId;
        bool        isMaster       = false;
        bool        localAuthority = false;
        bool        hostPresent    = false;
    };

    Snapshot takeSnapshot();
    bool     writeHostProperty(const char* reason);
    bool     requestMaster(const char* reason);
    bool     isOwnerPropertyLocal(const Snapshot& s);
    bool     isStable(const Snapshot& s);

    // ---- Runtime state ----
    std::atomic<int> propertyWrites{0};
    std::atomic<int> masterRequests{0};
    std::atomic<int> ownerChecks{0};

    uint64_t frameCounter           = 0;
    uint64_t lastPropertyWriteFrame = 0;
    uint64_t lastMasterRequestFrame = 0;
    int      stableFrames           = 0;

    std::string ownerRoomKey;
    std::string statusReason = "idle";
    int         statusCode   = 0;

    void setStatus(int code, const char* reason);
};
