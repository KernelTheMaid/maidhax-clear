#pragma once
#include <squirrel.h>

class ImDrawList;

namespace script {
    bool init();
    void shutdown();
    HSQUIRRELVM vm();

    bool execFile(const char* path);
    bool execString(const char* code);

    bool ensureScriptsDir();
    int  runAllScripts();
    void hotReload();

    void renderFrame(ImDrawList* dl);
    void tickFrame();

    ImDrawList* currentDrawList();

    SQInteger addDrawCallback(HSQUIRRELVM v);
    SQInteger addTickCallback(HSQUIRRELVM v);
    SQInteger removeCallback(HSQUIRRELVM v);
}
