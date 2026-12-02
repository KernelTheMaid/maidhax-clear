#include "script/script_engine.hpp"
#include "script/api.hpp"
#include "Includes/log.h"

#include <squirrel.h>
#include <sqstdaux.h>
#include <sqstdmath.h>
#include <sqstdstring.h>

#include <imgui.h>

#include <cstring>
#include <cstdio>
#include <cstdarg>
#include <mutex>
#include <vector>
#include <string>
#include <algorithm>
#include <chrono>
#include <sys/stat.h>
#include <sys/types.h>
#include <dirent.h>
#include <unistd.h>
#include <cerrno>

#include "ui/notifications/notification_manager.hpp"

namespace {
    HSQUIRRELVM g_vm = nullptr;
    std::recursive_mutex g_vmMutex;
    bool g_autoloadDone = false;
    ImDrawList* g_frameDrawList = nullptr;

    std::vector<HSQOBJECT> g_drawCallbacks;
    std::vector<HSQOBJECT> g_tickCallbacks;

    bool mkdirs(const char* path, mode_t mode) {
        std::string p(path);
        while (!p.empty() && p.back() == '/') p.pop_back();

        std::string cur;
        cur.reserve(p.size());
        for (size_t i = 0; i < p.size(); ++i) {
            cur += p[i];
            if (p[i] == '/' || i == p.size() - 1) {
                if (cur == "/" || cur.empty()) continue;
                struct stat st;
                if (stat(cur.c_str(), &st) == 0) {
                    if (!S_ISDIR(st.st_mode)) return false;
                    continue;
                }
                if (mkdir(cur.c_str(), mode) != 0 && errno != EEXIST) {
                    LOGE("Quirrel: mkdir %s failed: %d", cur.c_str(), errno);
                    return false;
                }
            }
        }
        return true;
    }

    bool endsWith(const char* s, const char* suffix) {
        size_t ls = strlen(s), lx = strlen(suffix);
        return ls >= lx && strcmp(s + ls - lx, suffix) == 0;
    }

    constexpr const char* kScriptsDir =
        "/storage/emulated/0/Android/data/com.catsbit.sandbox3d/files/scripts/";

    void sq_print(HSQUIRRELVM, const char* s, ...) {
        if (!s) return;
        va_list ap; va_start(ap, s);
        __android_log_vprint(ANDROID_LOG_INFO, "Quirrel", s, ap);
        va_end(ap);
    }

    void sq_error(HSQUIRRELVM, const char* s, ...) {
        if (!s) return;
        va_list ap; va_start(ap, s);
        __android_log_vprint(ANDROID_LOG_ERROR, "Quirrel", s, ap);
        va_end(ap);
    }
}

namespace script {

bool init() {
    std::lock_guard<std::recursive_mutex> lk(g_vmMutex);
    if (g_vm) return true;

    g_vm = sq_open(1024);
    if (!g_vm) return false;

    sq_setprintfunc(g_vm, sq_print, sq_error);
    sqstd_seterrorhandlers(g_vm);

    sq_pushroottable(g_vm);
    sqstd_register_mathlib(g_vm);
    sqstd_register_stringlib(g_vm);
    sq_pop(g_vm, 1);

    registerApi(g_vm);
    LOGI("Quirrel: VM initialised");
    return true;
}

void shutdown() {
    std::lock_guard<std::recursive_mutex> lk(g_vmMutex);
    for (auto& cb : g_drawCallbacks) sq_release(g_vm, &cb);
    for (auto& cb : g_tickCallbacks) sq_release(g_vm, &cb);
    g_drawCallbacks.clear();
    g_tickCallbacks.clear();
    if (g_vm) { sq_close(g_vm); g_vm = nullptr; }
    g_frameDrawList = nullptr;
}

HSQUIRRELVM vm() { return g_vm; }

ImDrawList* currentDrawList() { return g_frameDrawList; }

bool execString(const char* code) {
    if (!g_vm || !code) return false;
    std::lock_guard<std::recursive_mutex> lk(g_vmMutex);
    const SQInteger top = sq_gettop(g_vm);

    HSQOBJECT bindings;
    sq_pushroottable(g_vm);
    sq_getstackobj(g_vm, -1, &bindings);
    sq_addref(g_vm, &bindings);
    sq_poptop(g_vm);

    SQRESULT res = sq_compile(g_vm, code, (SQInteger)strlen(code),
                              "script", SQTrue, &bindings);
    sq_release(g_vm, &bindings);
    if (SQ_FAILED(res)) {
        LOGE("Quirrel: compile failed (res=%d)", (int)res);
        sq_settop(g_vm, top);
        return false;
    }

    sq_pushroottable(g_vm);
    if (SQ_FAILED(sq_call(g_vm, 1, SQFalse, SQTrue))) {
        LOGE("Quirrel: execution failed");
        sq_settop(g_vm, top);
        return false;
    }
    sq_settop(g_vm, top);
    return true;
}

bool execFile(const char* path) {
    if (!g_vm) {
        LOGE("Quirrel: execFile without VM");
        return false;
    }

    FILE* f = fopen(path, "rb");
    if (!f) {
        LOGE("Quirrel: cannot open %s", path);
        return false;
    }
    fseek(f, 0, SEEK_END);
    long size = ftell(f);
    fseek(f, 0, SEEK_SET);
    if (size <= 0) {
        LOGE("Quirrel: %s is empty", path);
        fclose(f);
        return false;
    }

    std::vector<char> buf(size + 1);
    size_t read = fread(buf.data(), 1, size, f);
    buf[read] = '\0';
    fclose(f);

    size_t off = 0;
    if (read >= 3 && (unsigned char)buf[0] == 0xEF &&
        (unsigned char)buf[1] == 0xBB && (unsigned char)buf[2] == 0xBF)
        off = 3;

    LOGI("Quirrel: executing %s (%zu bytes)", path, read);
    return execString(buf.data() + off);
}

bool ensureScriptsDir() {
    if (!mkdirs(kScriptsDir, 0777)) {
        LOGE("Quirrel: cannot create scripts dir");
        return false;
    }
    if (chmod(kScriptsDir, 0777) != 0) {
        LOGW("Quirrel: chmod scripts dir failed: %d", errno);
    }
    return true;
}

int runAllScripts() {
    if (!g_vm) return 0;
    std::lock_guard<std::recursive_mutex> lk(g_vmMutex);

    for (auto& cb : g_drawCallbacks) sq_release(g_vm, &cb);
    for (auto& cb : g_tickCallbacks) sq_release(g_vm, &cb);
    g_drawCallbacks.clear();
    g_tickCallbacks.clear();

    DIR* d = opendir(kScriptsDir);
    if (!d) {
        LOGE("Quirrel: opendir %s failed: %d", kScriptsDir, errno);
        return 0;
    }

    std::vector<std::string> files;
    struct dirent* e;
    while ((e = readdir(d)) != nullptr) {
        if (e->d_name[0] == '.') continue;
        if (!endsWith(e->d_name, ".nut")) continue;
        files.emplace_back(e->d_name);
    }
    closedir(d);

    std::sort(files.begin(), files.end());

    int ok = 0;
    for (auto& name : files) {
        std::string full = std::string(kScriptsDir) + name;
        LOGI("Quirrel: running %s", name.c_str());
        if (execFile(full.c_str())) ++ok;
        else                          LOGE("Quirrel: %s failed", name.c_str());
    }
    LOGI("Quirrel: %d/%zu scripts executed", ok, files.size());
    return ok;
}

void hotReload() {
    std::lock_guard<std::recursive_mutex> lk(g_vmMutex);
    shutdown();
    if (!init()) {
        LOGE("Quirrel: hot reload init failed");
        return;
    }
    if (ensureScriptsDir()) runAllScripts();
}

static void nullify(HSQOBJECT& o) {
    sq_resetobject(&o);
}

static bool isDead(const HSQOBJECT& o) { return sq_type(o) == OT_NULL; }

static void invokeCallbacks(std::vector<HSQOBJECT>& list) {
    bool compact = false;
    for (size_t i = 0; i < list.size(); ++i) {
        if (isDead(list[i])) { compact = true; continue; }
        const SQInteger top = sq_gettop(g_vm);
        sq_pushobject(g_vm, list[i]);
        sq_pushroottable(g_vm);
        SQRESULT r = sq_call(g_vm, 1, SQFalse, SQTrue);
        if (SQ_FAILED(r)) {
            LOGE("Quirrel: callback %d raised, unregistering", (int)i);
            sq_settop(g_vm, top);
            sq_release(g_vm, &list[i]);
            nullify(list[i]);
        } else {
            sq_settop(g_vm, top);
        }
    }
    if (!compact) return;
    size_t w = 0;
    for (size_t i = 0; i < list.size(); ++i)
        if (!isDead(list[i])) list[w++] = list[i];
    list.resize(w);
}

void renderFrame(ImDrawList* dl) {
    if (!g_vm) return;
    std::lock_guard<std::recursive_mutex> lk(g_vmMutex);

    if (!g_autoloadDone) {
        g_autoloadDone = true;
        if (ensureScriptsDir()) {
            int n = runAllScripts();
            if (n > 0)
                NotificationManager::get().add("Quirrel: " + std::to_string(n) + " scripts loaded");
        }
    }

    g_frameDrawList = dl;
    invokeCallbacks(g_drawCallbacks);
    g_frameDrawList = nullptr;
}

void tickFrame() {
    if (!g_vm || g_tickCallbacks.empty()) return;
    std::lock_guard<std::recursive_mutex> lk(g_vmMutex);
    invokeCallbacks(g_tickCallbacks);
}

SQInteger addDrawCallback(HSQUIRRELVM v) {
    if (sq_gettype(v, 2) != OT_CLOSURE && sq_gettype(v, 2) != OT_NATIVECLOSURE)
        return sq_throwerror(v, "onDraw(function) expected");
    std::lock_guard<std::recursive_mutex> lk(g_vmMutex);
    HSQOBJECT fn;
    sq_getstackobj(v, 2, &fn);
    sq_addref(g_vm, &fn);
    g_drawCallbacks.push_back(fn);
    sq_pushinteger(v, (SQInteger)(g_drawCallbacks.size() - 1));
    return 1;
}

SQInteger addTickCallback(HSQUIRRELVM v) {
    if (sq_gettype(v, 2) != OT_CLOSURE && sq_gettype(v, 2) != OT_NATIVECLOSURE)
        return sq_throwerror(v, "onTick(function) expected");
    std::lock_guard<std::recursive_mutex> lk(g_vmMutex);
    HSQOBJECT fn;
    sq_getstackobj(v, 2, &fn);
    sq_addref(g_vm, &fn);
    g_tickCallbacks.push_back(fn);
    sq_pushinteger(v, (SQInteger)(g_tickCallbacks.size() - 1));
    return 1;
}

SQInteger removeCallback(HSQUIRRELVM v) {
    SQInteger id = 0;
    if (SQ_FAILED(sq_getinteger(v, 2, &id)))
        return sq_throwerror(v, "off(id: int) expected");
    std::lock_guard<std::recursive_mutex> lk(g_vmMutex);
    auto drop = [&](std::vector<HSQOBJECT>& list) {
        if (id < 0 || (size_t)id >= list.size() || isDead(list[id])) return false;
        sq_release(g_vm, &list[id]);
        nullify(list[id]);
        return true;
    };
    sq_pushbool(v, drop(g_drawCallbacks) || drop(g_tickCallbacks) ? SQTrue : SQFalse);
    return 1;
}

}  // namespace script
