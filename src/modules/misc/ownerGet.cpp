#include "modules/misc/ownerGet.hpp"
#include "core/module_registry.hpp"
#include "game/gameFuncs.hpp"
#include "game/il2cpp_oop.hpp"
#include "ui/notifications/notification_manager.hpp"
#include "Includes/log.h"

#include <imgui.h>
#include <cstring>

std::string_view AutoOwner::name()     const noexcept { return "Auto Owner"; }
std::string_view AutoOwner::category() const noexcept { return "Player"; }
int              AutoOwner::page()     const noexcept { return 4; }

static inline void* invokeStatic(void* mi, void** args = nullptr) {
    if (!mi || !il2cpp_runtime_invoke) return nullptr;
    void* exc = nullptr;
    void* r   = il2cpp_runtime_invoke(mi, nullptr, args, &exc);
    return exc ? nullptr : r;
}
static inline bool unboxBool(void* obj) {
    if (!obj || !il2cpp_object_unbox) return false;
    return *static_cast<bool*>(il2cpp_object_unbox(obj));
}

bool AutoOwner::initApi() {
    if (apiReady) return true;
    if (!il2cpp_domain_get || !il2cpp_domain_assembly_open ||
        !il2cpp_assembly_get_image || !il2cpp_class_from_name ||
        !il2cpp_class_get_method_from_name || !il2cpp_runtime_invoke ||
        !il2cpp_object_new || !il2cpp_object_unbox) {
        return false;
    }
    void* domain = il2cpp_domain_get();
    if (!domain) return false;
    if (il2cpp_thread_attach) il2cpp_thread_attach(domain);

    auto openImage = [&](const char* n) -> void* {
        void* a = il2cpp_domain_assembly_open(domain, n);
        return a ? il2cpp_assembly_get_image(a) : nullptr;
    };

    void* punImage    = openImage("PhotonUnityNetworking");
    void* realtimeImg = openImage("PhotonRealtime");
    void* photon3Img  = openImage("Photon3Unity3D");
    void* gameImage   = openImage("Assembly-CSharp");

    if (!punImage || !realtimeImg || !photon3Img || !gameImage) {
        LOGE("AutoOwner: image(s) missing pun=%p rt=%p p3=%p game=%p",
             punImage, realtimeImg, photon3Img, gameImage);
        return false;
    }

    photonNetworkClass = il2cpp_class_from_name(punImage,    "Photon.Pun",            "PhotonNetwork");
    playerClass        = il2cpp_class_from_name(realtimeImg,"Photon.Realtime",        "Player");
    roomClass          = il2cpp_class_from_name(realtimeImg,"Photon.Realtime",        "Room");
    roomInfoClass      = il2cpp_class_from_name(realtimeImg,"Photon.Realtime",        "RoomInfo");
    hashtableClass     = il2cpp_class_from_name(photon3Img, "ExitGames.Client.Photon","Hashtable");
    authorityClass     = il2cpp_class_from_name(gameImage,  "",                       "SessionAuthority");

    if (!photonNetworkClass || !playerClass || !roomClass ||
        !roomInfoClass || !hashtableClass || !authorityClass) {
        LOGE("AutoOwner: class(es) missing");
        return false;
    }

    miGetInRoom               = il2cpp_class_get_method_from_name(photonNetworkClass, "get_InRoom",           0);
    miGetCurrentRoom          = il2cpp_class_get_method_from_name(photonNetworkClass, "get_CurrentRoom",      0);
    miGetLocalPlayer          = il2cpp_class_get_method_from_name(photonNetworkClass, "get_LocalPlayer",      0);
    miGetIsMaster             = il2cpp_class_get_method_from_name(photonNetworkClass, "get_IsMasterClient",   0);
    miSetMaster               = il2cpp_class_get_method_from_name(photonNetworkClass, "SetMasterClient",      1);

    miPlayerGetUserId         = il2cpp_class_get_method_from_name(playerClass,        "get_UserId",             0);
    miGetCustomProperties     = il2cpp_class_get_method_from_name(roomInfoClass,      "get_CustomProperties",   0);
    miRoomSetCustomProperties = il2cpp_class_get_method_from_name(roomClass,          "SetCustomProperties",    3);

    miHashCtor                = il2cpp_class_get_method_from_name(hashtableClass,     ".ctor",                  0);
    miHashSetItem             = il2cpp_class_get_method_from_name(hashtableClass,     "set_Item",               2);
    miHashGetItem             = il2cpp_class_get_method_from_name(hashtableClass,     "get_Item",               1);

    miGetHostUserId           = il2cpp_class_get_method_from_name(authorityClass,     "get_HostUserId",         0);
    miGetHostPresent          = il2cpp_class_get_method_from_name(authorityClass,     "get_HostPresent",        0);
    miGetLocalAuthority       = il2cpp_class_get_method_from_name(authorityClass,     "get_LocalHasAuthority",  0);

    if (!miGetInRoom || !miGetCurrentRoom || !miGetLocalPlayer || !miSetMaster ||
        !miPlayerGetUserId || !miGetCustomProperties || !miRoomSetCustomProperties ||
        !miHashCtor || !miHashSetItem || !miGetHostUserId) {
        LOGE("AutoOwner: method(s) missing");
        return false;
    }

    apiReady = true;
    LOGI("AutoOwner: API ready");
    return true;
}

AutoOwner::Snapshot AutoOwner::takeSnapshot() {
    Snapshot s;
    if (!initApi()) return s;
    IL2CPP::ensureAttached();

    if (void* r = invokeStatic(miGetInRoom))      s.inRoom  = unboxBool(r);
    s.room   = invokeStatic(miGetCurrentRoom);
    s.player = invokeStatic(miGetLocalPlayer);

    if (miGetIsMaster)       if (void* r = invokeStatic(miGetIsMaster))       s.isMaster       = unboxBool(r);
    if (miGetLocalAuthority) if (void* r = invokeStatic(miGetLocalAuthority)) s.localAuthority = unboxBool(r);
    if (miGetHostPresent)    if (void* r = invokeStatic(miGetHostPresent))    s.hostPresent    = unboxBool(r);

    if (s.player) {
        IL2CPP::Object p(s.player);
        auto m = p.getMethod("get_UserId", 0);
        if (m.valid()) {
            IL2CPP::Object r = m();
            if (r.valid()) s.localId = IL2CPP::String(r.get()).toUtf8();
        }
    }
    if (miGetHostUserId) {
        if (void* r = invokeStatic(miGetHostUserId)) {
            s.hostId = IL2CPP::String(r).toUtf8();
        }
    }
    return s;
}

bool AutoOwner::isOwnerPropertyLocal(const Snapshot& s) {
    return !s.localId.empty() && !s.hostId.empty() && s.localId == s.hostId;
}

bool AutoOwner::isStable(const Snapshot& s) {
    return s.inRoom && isOwnerPropertyLocal(s) && s.isMaster && s.localAuthority;
}

bool AutoOwner::writeHostProperty(const char* reason) {
    Snapshot s = takeSnapshot();
    if (!s.inRoom || !s.room || !s.player || s.localId.empty()) {
        LOGI("AutoOwner: writeHostProperty skip (%s) reason=invalid", reason);
        return false;
    }

    IL2CPP::String keyStr("HO");
    IL2CPP::String valStr(s.localId);
    if (!keyStr.valid() || !valStr.valid()) return false;

    void* table = il2cpp_object_new(hashtableClass);
    if (!table) return false;

    {
        void* exc = nullptr;
        il2cpp_runtime_invoke(miHashCtor, table, nullptr, &exc);
        if (exc) { LOGE("AutoOwner: Hashtable .ctor threw"); return false; }
    }
    {
        void* args[2] = { keyStr.get(), valStr.get() };
        void* exc     = nullptr;
        il2cpp_runtime_invoke(miHashSetItem, table, args, &exc);
        if (exc) { LOGE("AutoOwner: Hashtable.set_Item threw"); return false; }
    }

    bool accepted = false;
    {
        void* args[3] = { table, nullptr, nullptr };
        void* exc     = nullptr;
        void* r       = il2cpp_runtime_invoke(miRoomSetCustomProperties, s.room, args, &exc);
        if (!exc && r) accepted = unboxBool(r);
    }

    propertyWrites++;
    LOGI("AutoOwner: HOST_PROPERTY_REQUEST reason=%s accepted=%d oldHost=%s newHost=%s",
         reason, accepted, s.hostId.c_str(), s.localId.c_str());
    return accepted;
}

bool AutoOwner::requestMaster(const char* reason) {
    Snapshot s = takeSnapshot();
    if (!s.inRoom || !s.player) return false;
    if (s.isMaster)             return true;

    bool accepted = false;
    {
        void* args[1] = { s.player };
        void* exc     = nullptr;
        void* r       = il2cpp_runtime_invoke(miSetMaster, nullptr, args, &exc);
        if (!exc && r) accepted = unboxBool(r);
    }
    masterRequests++;
    LOGI("AutoOwner: MASTER_REQUEST reason=%s accepted=%d", reason, accepted);
    return accepted;
}

// ---------- lifecycle ----------
void AutoOwner::resetState() {
    frameCounter           = 0;
    lastPropertyWriteFrame = 0;
    lastMasterRequestFrame = 0;
    stableFrames           = 0;
    ownerRoomKey.clear();
    statusReason           = "idle";
    statusCode             = 0;
    propertyWrites         = 0;
    masterRequests         = 0;
    ownerChecks            = 0;
}

void AutoOwner::onEnable() {
    initApi();
    resetState();
}

void AutoOwner::onDisable() {
    resetState();

    apiReady           = false;
    photonNetworkClass = nullptr;
    playerClass        = nullptr;
    roomClass          = nullptr;
    roomInfoClass      = nullptr;
    hashtableClass     = nullptr;
    authorityClass     = nullptr;

    miGetInRoom               = nullptr;
    miGetCurrentRoom          = nullptr;
    miGetLocalPlayer          = nullptr;
    miGetIsMaster             = nullptr;
    miSetMaster               = nullptr;
    miPlayerGetUserId         = nullptr;
    miGetCustomProperties     = nullptr;
    miRoomSetCustomProperties = nullptr;
    miHashCtor                = nullptr;
    miHashSetItem             = nullptr;
    miHashGetItem             = nullptr;
    miGetHostUserId           = nullptr;
    miGetHostPresent          = nullptr;
    miGetLocalAuthority       = nullptr;
}

// ---------- tick ----------
void AutoOwner::onTick() {
    if (!initApi()) return;
    IL2CPP::ensureAttached();

    frameCounter++;
    if ((frameCounter & 1) != 0) return;

    ownerChecks++;

    Snapshot s = takeSnapshot();

    std::string roomKey = s.room ? std::to_string((uintptr_t)s.room) : "";
    if (roomKey != ownerRoomKey) {
        ownerRoomKey           = roomKey;
        stableFrames           = 0;
        lastPropertyWriteFrame = frameCounter;
        lastMasterRequestFrame = frameCounter;
    }

    if (ownerRoomKey.empty()) { setStatus(3, "WAITING_ROOM"); return; }

    if (isStable(s)) {
        stableFrames++;
        if (stableFrames >= 3) { setStatus(2, "STABLE"); return; }
        setStatus(1, "STABILIZING");
        return;
    }
    stableFrames = 0;

    if (!isOwnerPropertyLocal(s)) {
        if (frameCounter - lastPropertyWriteFrame >= 30) {
            lastPropertyWriteFrame = frameCounter;
            writeHostProperty("PropertyRetry");
        }
    } else if (!s.isMaster) {
        if (frameCounter - lastMasterRequestFrame >= 15) {
            lastMasterRequestFrame = frameCounter;
            requestMaster("HostAlreadyLocal");
        }
    }
    setStatus(1, "ACTIVE");
}

void AutoOwner::setStatus(int code, const char* reason) {
    statusCode   = code;
    statusReason = reason;
}

// ---------- UI ----------
void AutoOwner::onRender() {
    bool en = isEnabled();
    if (ImGui::Checkbox("Auto Owner", &en)) setEnabled(en);

    const char* stateText = "IDLE";
    ImVec4 col(0.6f, 0.6f, 0.6f, 1.0f);
    switch (statusCode) {
        case 1: stateText = "RUNNING"; col = ImVec4(1.0f, 0.8f, 0.3f, 1.0f); break;
        case 2: stateText = "STABLE";  col = ImVec4(0.3f, 1.0f, 0.3f, 1.0f); break;
        case 3: stateText = "WAITING"; col = ImVec4(0.6f, 0.8f, 1.0f, 1.0f); break;
        case 4: stateText = "ERROR";   col = ImVec4(1.0f, 0.3f, 0.3f, 1.0f); break;
    }
    ImGui::TextColored(col, "State: %s", stateText);
    ImGui::Text("Reason: %s",    statusReason.c_str());
    ImGui::Text("Checks: %d",    ownerChecks.load());
    ImGui::Text("Property writes: %d", propertyWrites.load());
    ImGui::Text("Master requests: %d", masterRequests.load());

    if (!apiReady) {
        ImGui::TextColored(ImVec4(1, 0.4f, 0.4f, 1), "API not ready (нет il2cpp_object_new?)");
    }
}

REGISTER_MODULE(AutoOwner)
