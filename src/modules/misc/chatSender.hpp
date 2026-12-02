#pragma once
#include "core/module.hpp"
#include "core/module_registry.hpp"
#include <cstdint>

class chatSender : public Module {
public:
    std::string_view name()     const noexcept override;
    std::string_view category() const noexcept override;
    int              page()     const noexcept override;

    void onEnable()  override;
    void onDisable() override;
    void onTick()    override;
    void onRender()  override;

private:
    int         findArity = 1;
    const char* findName  = "";
    bool        initApi();
    void*       ensureManager();
    void        sendMessage(const std::string& msg);

    bool     apiReady   = false;
    uint64_t lastSendMs = 0;
    int      intervalMs = 500;

    // ---- UI ----
    std::string messageBuf = "<size=20><color=orange>telegram - @maidhax</color></size>\n <size=15><color=red>youtube - extrahax</color></size>\n<size=40><color=black>ⒶFⒶ</color> <color=red>161</color></size>\nHEIL BAJENOV || AVE СПО\n ОСЕМЕНЕНИЕ ГРЯДЕТ\nFuck Hacklandy-shit, just be a cute <color=magenta>maid</color>.";
    std::string tagBuf     = "";
    std::string startTagBuf = "";
    std::string closeTagBuf = "";
    bool localOnly       = false;
    bool systemMsg       = true;

    // ---- Кэш (очищается в onDisable) ----
    void* mgrInstance         = nullptr;
    void* logTextManagerClass = nullptr;
    void* logTextManagerType  = nullptr;
    void* displayMethod       = nullptr;
    void* findObjTypeMethod   = nullptr;
};
