#include "modules/misc/chatSender.hpp"
#include "ui/notifications/notification_manager.hpp"
#include "Includes/utils.h"
#include "game/gameFuncs.hpp"
#include "Includes/log.h"
#include <imgui.h>
#include <ctime>
#include <cstring>

std::string_view chatSender::name()     const noexcept { return "chatSender"; }
std::string_view chatSender::category() const noexcept { return "Misc"; }
int              chatSender::page()     const noexcept { return 4; }

static uint64_t chatNowMs() {
    struct timespec ts;
    clock_gettime(CLOCK_MONOTONIC, &ts);
    return (uint64_t)ts.tv_sec * 1000ull + (uint64_t)ts.tv_nsec / 1000000ull;
}

static void* methodAddr(void* mi) {
    return mi ? *reinterpret_cast<void**>(mi) : nullptr;
}

// =====================================================================
// Инициализация il2cpp-классов и методов
// =====================================================================
bool chatSender::initApi() {
    if (apiReady) return true;
    if (!il2cpp_domain_get || !il2cpp_domain_assembly_open || !il2cpp_assembly_get_image ||
        !il2cpp_class_from_name || !il2cpp_class_get_method_from_name) {
        LOGE("chatSender: il2cpp-api not ready");
        return false;
    }

    void* domain = il2cpp_domain_get();
    if (!domain) { LOGE("chatSender: no domain"); return false; }
    if (il2cpp_thread_attach) il2cpp_thread_attach(domain);

    auto openImage = [&](const char* n) -> void* {
        void* a = il2cpp_domain_assembly_open(domain, n);
        return a ? il2cpp_assembly_get_image(a) : nullptr;
    };

    void* gameImage = openImage("Assembly-CSharp");
    void* coreImage = openImage("UnityEngine.CoreModule");
    if (!gameImage || !coreImage) {
        LOGE("chatSender: images missing game=%p core=%p", gameImage, coreImage);
        return false;
    }

    logTextManagerClass = il2cpp_class_from_name(gameImage, "",               "LogTextManager");
    if (!logTextManagerClass)
        logTextManagerClass = il2cpp_class_from_name(gameImage, "Sandbox3D.Modes", "LogTextManager");
    if (!logTextManagerClass)
        logTextManagerClass = il2cpp_class_from_name(gameImage, "Sandbox3D",       "LogTextManager");
    if (!logTextManagerClass) {
        LOGE("chatSender: LogTextManager class not found");
        return false;
    }

    displayMethod = il2cpp_class_get_method_from_name(logTextManagerClass, "DisplayMessage", 6);
    if (!displayMethod) {
        LOGE("chatSender: DisplayMessage(6) not found");
        return false;
    }

    void* objectClass = il2cpp_class_from_name(coreImage, "UnityEngine", "Object");
    if (!objectClass) { LOGE("chatSender: UnityEngine.Object class missing"); return false; }

    struct { const char* name; int arity; } cands[] = {
        { "FindObjectOfType",     2 },
        { "FindObjectOfType",     1 },
        { "FindAnyObjectByType",  2 },
        { "FindFirstObjectByType",2 },
        { "FindAnyObjectByType",  1 },
        { "FindFirstObjectByType",1 },
    };

    for (auto& c : cands) {
        void* mi = il2cpp_class_get_method_from_name(objectClass, c.name, c.arity);
        if (mi) {
            findObjTypeMethod = mi;
            findArity         = c.arity;
            findName          = c.name;
            break;
        }
    }
    LOGI("chatSender: find method = %s/%d (%p)", findName, findArity, findObjTypeMethod);

    if (il2cpp_class_get_type && il2cpp_type_get_object) {
        void* t = il2cpp_class_get_type(logTextManagerClass);
        if (t) logTextManagerType = il2cpp_type_get_object(t);
    }

    if (!findObjTypeMethod || !logTextManagerType || !il2cpp_runtime_invoke) {
        LOGE("chatSender: findObj=%p type=%p invoke=%p",
             findObjTypeMethod, logTextManagerType, il2cpp_runtime_invoke);
        return false;
    }

    apiReady = true;
    LOGI("chatSender: API ready (display=%p find=%p type=%p)",
         displayMethod, findObjTypeMethod, logTextManagerType);
    return true;
}

void* chatSender::ensureManager() {
    if (!findObjTypeMethod || !logTextManagerClass)
        return nullptr;

    if (il2cpp_thread_attach && il2cpp_domain_get) {
        void* domain = il2cpp_domain_get();
        if (domain) il2cpp_thread_attach(domain);
    }

    logTextManagerType = nullptr;
    if (il2cpp_class_get_type && il2cpp_type_get_object) {
        void* t = il2cpp_class_get_type(logTextManagerClass);
        if (t) logTextManagerType = il2cpp_type_get_object(t);
    }
    if (!logTextManagerType) return nullptr;

    void* result = nullptr;
    if (findArity == 1) {
        using Fn = void* (*)(void*, void*);
        auto fn = reinterpret_cast<Fn>(methodAddr(findObjTypeMethod));
        if (!fn) return nullptr;
        result = fn(logTextManagerType, findObjTypeMethod);
    } else {
        using Fn = void* (*)(void*, int32_t, void*);
        auto fn = reinterpret_cast<Fn>(methodAddr(findObjTypeMethod));
        if (!fn) return nullptr;
        int32_t includeInactive = 1;
        result = fn(logTextManagerType, includeInactive, findObjTypeMethod);
    }

    mgrInstance = result;
    LOGI("chatSender: %s/%d -> mgr=%p", findName, findArity, result);
    return result;
}

void chatSender::sendMessage(const std::string& msg) {
    if (!initApi()) return;

    void* mgr = ensureManager();
    if (!mgr) {
        NotificationManager::get().add("ChatSender: LogTextManager не найден");
        return;
    }
    if (!il2cpp_runtime_invoke) {
        LOGE("chatSender: il2cpp_runtime_invoke null");
        return;
    }

    void* msgStr   = monoStringfy(msg);
    void* tagStr   = monoStringfy(tagBuf);
    void* startStr = monoStringfy(startTagBuf);
    void* closeStr = monoStringfy(closeTagBuf);
    if (!msgStr || !tagStr || !startStr || !closeStr) {
        LOGE("chatSender: monoStringfy failed");
        return;
    }

    bool localVal = localOnly;
    bool sysVal   = systemMsg;
    void* args[6] = { msgStr, tagStr, startStr, closeStr, &localVal, &sysVal };

    void* exc = nullptr;
    il2cpp_runtime_invoke(displayMethod, mgr, args, &exc);

    if (exc) {
    } else {
    }
}

// =====================================================================
// Lifecycle + Tick (вызывается фреймворком только для включённых модулей)
// =====================================================================
void chatSender::onEnable() {
    initApi();
    lastSendMs = 0;
}

void chatSender::onDisable() {
    lastSendMs         = 0;
    mgrInstance        = nullptr;
    logTextManagerClass= nullptr;
    logTextManagerType = nullptr;
    displayMethod      = nullptr;
    findObjTypeMethod  = nullptr;
    apiReady           = false;
}

void chatSender::onTick() {
    if (!initApi()) return;

    uint64_t now = chatNowMs();
    if (now - lastSendMs < (uint64_t)intervalMs) return;
    lastSendMs = now;

    sendMessage(messageBuf);
}

// =====================================================================
// UI
// =====================================================================
void chatSender::onRender() {
    if (!apiReady && isEnabled()) {
        ImGui::TextColored(ImVec4(1.0f, 0.6f, 0.2f, 1.0f), "API не инициализировано");
    }

    bool en = isEnabled();
    if (ImGui::Checkbox("Включить авто-отправку", &en)) setEnabled(en);

    ImGui::InputInt("Интервал (мс)", &intervalMs);
    if (intervalMs < 500)   intervalMs = 500;
    if (intervalMs > 60000) intervalMs = 60000;

    ImGui_InputTextAndroid("Сообщение", &messageBuf);
    ImGui_InputTextAndroid("Tag",       &tagBuf);
    ImGui_InputTextAndroid("StartTag",  &startTagBuf);
    ImGui_InputTextAndroid("CloseTag",  &closeTagBuf);

    ImGui::Checkbox("Только локально (local)", &localOnly);
    ImGui::SameLine();
    ImGui::Checkbox("Как системное (system)",  &systemMsg);

    ImGui::Separator();

    if (ImGui::Button("Отправить сейчас")) sendMessage(messageBuf);
    ImGui::SameLine();
    if (ImGui::Button("Найти LogTextManager")) {
        initApi();
        mgrInstance = nullptr;
        void* m = ensureManager();
        char b[128];
        snprintf(b, sizeof(b), "ChatSender: mgr=%p", m);
        NotificationManager::get().add(b);
    }

    ImGui::Separator();
    ImGui::Text("MethodInfo*: %p", displayMethod);
    ImGui::Text("Manager:     %p", mgrInstance);
    ImGui::Text("Type(obj):   %p", logTextManagerType);
    ImGui::Text("Last send:   %llu ms", (unsigned long long)lastSendMs);
}

REGISTER_MODULE(chatSender);
