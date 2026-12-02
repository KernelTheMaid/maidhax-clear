#include "script/api.hpp"
#include "script/script_engine.hpp"
#include "core/module_registry.hpp"
#include "ui/notifications/notification_manager.hpp"
#include "Includes/log.h"
#include "il2cpp/il2cpp_oop.hpp"
#include <squirrel.h>
#include <imgui.h>

#include <cmath>
#include <chrono>
#include <string>
#include <vector>

namespace script {

bool enableModule(const std::string& name, bool enable);
bool toggleModule(const std::string& name);
bool isModuleEnabled(const std::string& name);

static SQInteger sqEnableModule(HSQUIRRELVM v) {
    const char* name = nullptr;
    if (SQ_FAILED(sq_getstring(v, 2, &name)))
        return sq_throwerror(v, "enableModule(name: string, [enable: bool]) expected");
    SQBool enable = SQTrue;
    if (sq_gettop(v) >= 3) sq_getbool(v, 3, &enable);
    sq_pushbool(v, enableModule(name, enable == SQTrue) ? SQTrue : SQFalse);
    return 1;
}

static SQInteger sqToggleModule(HSQUIRRELVM v) {
    const char* name = nullptr;
    if (SQ_FAILED(sq_getstring(v, 2, &name)))
        return sq_throwerror(v, "toggleModule(name: string) expected");
    sq_pushbool(v, toggleModule(name) ? SQTrue : SQFalse);
    return 1;
}

static SQInteger sqIsModuleEnabled(HSQUIRRELVM v) {
    const char* name = nullptr;
    if (SQ_FAILED(sq_getstring(v, 2, &name)))
        return sq_throwerror(v, "isModuleEnabled(name: string) expected");
    sq_pushbool(v, isModuleEnabled(name) ? SQTrue : SQFalse);
    return 1;
}

bool enableModule(const std::string& name, bool enable) {
    for (auto& m : ModuleRegistry::get().all()) {
        if (m->name() == name) {
            m->setEnabled(enable);
            return true;
        }
    }
    return false;
}

bool toggleModule(const std::string& name) {
    for (auto& m : ModuleRegistry::get().all()) {
        if (m->name() == name) {
            m->setEnabled(!m->isEnabled());
            return true;
        }
    }
    return false;
}

bool isModuleEnabled(const std::string& name) {
    for (auto& m : ModuleRegistry::get().all()) {
        if (m->name() == name) return m->isEnabled();
    }
    return false;
}

SQInteger moduleNames(HSQUIRRELVM v) {
    sq_newarray(v, 0);
    for (auto& m : ModuleRegistry::get().all()) {
        sq_pushstring(v, m->name().data(), (SQInteger)m->name().size());
        sq_arrayappend(v, -2);
    }
    return 1;
}

SQInteger notify(HSQUIRRELVM v) {
    const char* text = nullptr;
    if (SQ_FAILED(sq_getstring(v, 2, &text)))
        return sq_throwerror(v, "notify(text: string, [level: int]) expected");
    SQInteger level = 0;
    if (sq_gettop(v) >= 3) sq_getinteger(v, 3, &level);

    NotificationType type = NOTIFY;
    if (level == 1) type = WARNING;
    else if (level >= 2) type = ERROR;

    NotificationManager::get().add(text, type);
    return 0;
}

SQInteger logMsg(HSQUIRRELVM v) {
    const char* text = nullptr;
    if (SQ_FAILED(sq_getstring(v, 2, &text)))
        return sq_throwerror(v, "log(text: string) expected");
    LOGI("Script: %s", text);
    return 0;
}

SQInteger screenWidth(HSQUIRRELVM) {
    ImGuiIO& io = ImGui::GetIO();
    sq_pushfloat(vm(), (SQFloat)io.DisplaySize.x);
    return 1;
}

SQInteger screenHeight(HSQUIRRELVM) {
    ImGuiIO& io = ImGui::GetIO();
    sq_pushfloat(vm(), (SQFloat)io.DisplaySize.y);
    return 1;
}

SQInteger fps(HSQUIRRELVM) {
    ImGuiIO& io = ImGui::GetIO();
    sq_pushfloat(vm(), (SQFloat)io.Framerate);
    return 1;
}

SQInteger timeMs(HSQUIRRELVM) {
    auto now = std::chrono::duration_cast<std::chrono::milliseconds>(
        std::chrono::system_clock::now().time_since_epoch()).count();
    sq_pushinteger(vm(), (SQInteger)now);
    return 1;
}

SQInteger makeColor(HSQUIRRELVM v) {
    SQFloat r = 255, g = 255, b = 255, a = 255;
    if (sq_gettop(v) >= 2 && SQ_SUCCEEDED(sq_getfloat(v, 2, &r))) {
        if (sq_gettop(v) >= 3) sq_getfloat(v, 3, &g);
        if (sq_gettop(v) >= 4) sq_getfloat(v, 4, &b);
        if (sq_gettop(v) >= 5) sq_getfloat(v, 5, &a);
    } else {
        return sq_throwerror(v, "color(r, g, b, [a]) expected");
    }
    auto cl = [](SQFloat c) {
        SQInteger i = (SQInteger)c;
        if (i < 0) i = 0;
        if (i > 255) i = 255;
        return (SQUnsignedInteger32)i;
    };
    sq_pushinteger(v, (SQInteger)IM_COL32(cl(r), cl(g), cl(b), cl(a)));
    return 1;
}

static SQInteger globalGet(HSQUIRRELVM v) {
    const char* name = nullptr;
    if (SQ_FAILED(sq_getstring(v, 2, &name)))
        return sq_throwerror(v, "get(name: string, [default]) expected");
    const SQInteger top = sq_gettop(v);
    sq_pushroottable(v);
    sq_pushstring(v, name, -1);
    if (SQ_SUCCEEDED(sq_rawget(v, -2))) return 1;
    sq_settop(v, top);
    if (top >= 3) sq_push(v, 3);
    else          sq_pushnull(v);
    return 1;
}

static SQInteger globalSet(HSQUIRRELVM v) {
    const char* name = nullptr;
    if (SQ_FAILED(sq_getstring(v, 2, &name)) || sq_gettop(v) < 3)
        return sq_throwerror(v, "set(name: string, value) expected");
    sq_pushroottable(v);
    sq_pushstring(v, name, -1);
    sq_push(v, 3);
    sq_rawset(v, -3);
    sq_pop(v, 1);
    return 0;
}

static ImDrawList* dl() {
    ImDrawList* d = currentDrawList();
    if (!d) sq_throwerror(vm(), "draw is only available inside onDraw()");
    return d;
}

static int pushDefaultColor(HSQUIRRELVM v, int idx, ImU32 def) {
    SQInteger col = def;
    if (sq_gettop(v) >= idx) sq_getinteger(v, idx, &col);
    return (int)col;
}

static float pushDefaultFloat(HSQUIRRELVM v, int idx, float def) {
    SQFloat f = def;
    if (sq_gettop(v) >= idx) sq_getfloat(v, idx, &f);
    return (float)f;
}

SQInteger drawText(HSQUIRRELVM v) {
    ImDrawList* d = dl(); if (!d) return 0;
    const char* text = nullptr;
    SQFloat x = 0, y = 0;
    if (SQ_FAILED(sq_getstring(v, 2, &text)) ||
        SQ_FAILED(sq_getfloat(v, 3, &x)) ||
        SQ_FAILED(sq_getfloat(v, 4, &y)))
        return sq_throwerror(v, "draw.text(str, x, y, [size], [color]) expected");

    float size = pushDefaultFloat(v, 5, 20.f);
    ImU32 col = (ImU32)pushDefaultColor(v, 6, IM_COL32_WHITE);
    d->AddText(ImGui::GetFont(), size, ImVec2((float)x, (float)y), col, text);
    return 0;
}

SQInteger drawRect(HSQUIRRELVM v) {
    ImDrawList* d = dl(); if (!d) return 0;
    SQFloat x, y, w, h;
    if (SQ_FAILED(sq_getfloat(v, 2, &x)) || SQ_FAILED(sq_getfloat(v, 3, &y)) ||
        SQ_FAILED(sq_getfloat(v, 4, &w)) || SQ_FAILED(sq_getfloat(v, 5, &h)))
        return sq_throwerror(v, "draw.rect(x, y, w, h, [thickness], [color]) expected");

    float th = pushDefaultFloat(v, 6, 1.f);
    ImU32 col = (ImU32)pushDefaultColor(v, 7, IM_COL32_WHITE);
    d->AddRect(ImVec2((float)x, (float)y), ImVec2((float)(x + w), (float)(y + h)), col, 0.f, 0, th);
    return 0;
}

SQInteger drawRectFilled(HSQUIRRELVM v) {
    ImDrawList* d = dl(); if (!d) return 0;
    SQFloat x, y, w, h;
    if (SQ_FAILED(sq_getfloat(v, 2, &x)) || SQ_FAILED(sq_getfloat(v, 3, &y)) ||
        SQ_FAILED(sq_getfloat(v, 4, &w)) || SQ_FAILED(sq_getfloat(v, 5, &h)))
        return sq_throwerror(v, "draw.rectFilled(x, y, w, h, [color]) expected");

    ImU32 col = (ImU32)pushDefaultColor(v, 6, IM_COL32_WHITE);
    d->AddRectFilled(ImVec2((float)x, (float)y), ImVec2((float)(x + w), (float)(y + h)), col);
    return 0;
}

SQInteger drawLine(HSQUIRRELVM v) {
    ImDrawList* d = dl(); if (!d) return 0;
    SQFloat x1, y1, x2, y2;
    if (SQ_FAILED(sq_getfloat(v, 2, &x1)) || SQ_FAILED(sq_getfloat(v, 3, &y1)) ||
        SQ_FAILED(sq_getfloat(v, 4, &x2)) || SQ_FAILED(sq_getfloat(v, 5, &y2)))
        return sq_throwerror(v, "draw.line(x1, y1, x2, y2, [thickness], [color]) expected");

    float th = pushDefaultFloat(v, 6, 1.f);
    ImU32 col = (ImU32)pushDefaultColor(v, 7, IM_COL32_WHITE);
    d->AddLine(ImVec2((float)x1, (float)y1), ImVec2((float)x2, (float)y2), col, th);
    return 0;
}

SQInteger drawCircle(HSQUIRRELVM v) {
    ImDrawList* d = dl(); if (!d) return 0;
    SQFloat x, y, r;
    if (SQ_FAILED(sq_getfloat(v, 2, &x)) || SQ_FAILED(sq_getfloat(v, 3, &y)) ||
        SQ_FAILED(sq_getfloat(v, 4, &r)))
        return sq_throwerror(v, "draw.circle(x, y, r, [segments], [thickness], [color]) expected");

    SQInteger seg = 0;
    if (sq_gettop(v) >= 5) sq_getinteger(v, 5, &seg);
    float th = pushDefaultFloat(v, 6, 1.f);
    ImU32 col = (ImU32)pushDefaultColor(v, 7, IM_COL32_WHITE);
    d->AddCircle(ImVec2((float)x, (float)y), (float)r, col, (int)seg, th);
    return 0;
}

SQInteger drawCircleFilled(HSQUIRRELVM v) {
    ImDrawList* d = dl(); if (!d) return 0;
    SQFloat x, y, r;
    if (SQ_FAILED(sq_getfloat(v, 2, &x)) || SQ_FAILED(sq_getfloat(v, 3, &y)) ||
        SQ_FAILED(sq_getfloat(v, 4, &r)))
        return sq_throwerror(v, "draw.circleFilled(x, y, r, [segments], [color]) expected");

    SQInteger seg = 0;
    if (sq_gettop(v) >= 5) sq_getinteger(v, 5, &seg);
    ImU32 col = (ImU32)pushDefaultColor(v, 6, IM_COL32_WHITE);
    d->AddCircleFilled(ImVec2((float)x, (float)y), (float)r, col, (int)seg);
    return 0;
}

SQInteger drawTriangle(HSQUIRRELVM v) {
    ImDrawList* d = dl(); if (!d) return 0;
    SQFloat x1, y1, x2, y2, x3, y3;
    if (SQ_FAILED(sq_getfloat(v, 2, &x1)) || SQ_FAILED(sq_getfloat(v, 3, &y1)) ||
        SQ_FAILED(sq_getfloat(v, 4, &x2)) || SQ_FAILED(sq_getfloat(v, 5, &y2)) ||
        SQ_FAILED(sq_getfloat(v, 6, &x3)) || SQ_FAILED(sq_getfloat(v, 7, &y3)))
        return sq_throwerror(v, "draw.triangle(x1, y1, x2, y2, x3, y3, [thickness], [color]) expected");

    float th = pushDefaultFloat(v, 8, 1.f);
    ImU32 col = (ImU32)pushDefaultColor(v, 9, IM_COL32_WHITE);
    d->AddTriangle(ImVec2((float)x1, (float)y1), ImVec2((float)x2, (float)y2),
                   ImVec2((float)x3, (float)y3), col, th);
    return 0;
}

SQInteger drawTriangleFilled(HSQUIRRELVM v) {
    ImDrawList* d = dl(); if (!d) return 0;
    SQFloat x1, y1, x2, y2, x3, y3;
    if (SQ_FAILED(sq_getfloat(v, 2, &x1)) || SQ_FAILED(sq_getfloat(v, 3, &y1)) ||
        SQ_FAILED(sq_getfloat(v, 4, &x2)) || SQ_FAILED(sq_getfloat(v, 5, &y2)) ||
        SQ_FAILED(sq_getfloat(v, 6, &x3)) || SQ_FAILED(sq_getfloat(v, 7, &y3)))
        return sq_throwerror(v, "draw.triangleFilled(x1, y1, ..., [color]) expected");

    ImU32 col = (ImU32)pushDefaultColor(v, 8, IM_COL32_WHITE);
    d->AddTriangleFilled(ImVec2((float)x1, (float)y1), ImVec2((float)x2, (float)y2),
                         ImVec2((float)x3, (float)y3), col);
    return 0;
}

SQInteger drawPolyline(HSQUIRRELVM v) {
    ImDrawList* d = dl(); if (!d) return 0;
    SQInteger arrIdx = 2;
    if (sq_gettype(v, arrIdx) != OT_ARRAY)
        return sq_throwerror(v, "draw.polyline(points: array, [thickness], [closed], [color]) expected");

    std::vector<ImVec2> pts;
    sq_pushnull(v);
    while (SQ_SUCCEEDED(sq_next(v, arrIdx))) {
        SQFloat x = 0, y = 0;
        if (sq_gettype(v, -1) == OT_TABLE) {
            const char* key = "x";
            sq_pushstring(v, key, -1);
            if (SQ_SUCCEEDED(sq_get(v, -2))) { sq_getfloat(v, -1, &x); sq_pop(v, 1); }
            sq_pushstring(v, "y", -1);
            if (SQ_SUCCEEDED(sq_get(v, -2))) { sq_getfloat(v, -1, &y); sq_pop(v, 1); }
        } else {
            return sq_throwerror(v, "polyline points must be tables {x, y}");
        }
        pts.emplace_back((float)x, (float)y);
        sq_pop(v, 2);
    }
    sq_pop(v, 1);
    if (pts.size() < 2)
        return sq_throwerror(v, "polyline needs at least 2 points");

    float th = pushDefaultFloat(v, 3, 1.f);
    SQBool closed = SQFalse;
    if (sq_gettop(v) >= 4) sq_getbool(v, 4, &closed);
    ImU32 col = (ImU32)pushDefaultColor(v, 5, IM_COL32_WHITE);

    ImDrawFlags flags = closed ? ImDrawFlags_Closed : 0;
    d->AddPolyline(pts.data(), (int)pts.size(), col, th, flags);
    return 0;
}

SQInteger findClass(HSQUIRRELVM v){
    const char* cl = nullptr;
    const char* nm = nullptr;
    if (SQ_FAILED(sq_getstring(v, 2, &nm)))
        return sq_throwerror(v, "findclass(namespace) expected");
    if (SQ_FAILED(sq_getstring(v, 3, &cl)))
        return sq_throwerror(v, "findclass(class) expected");
    
    
    sq_pushuserpointer(v, IL2CPP::Class::fromName("Assembly-CSharp", nm, cl));
    return 0;
}

void registerApi(HSQUIRRELVM v) {
    sq_pushroottable(v);

    sq_pushstring(v, "MaidHax", -1);
    sq_newtable(v);

    struct FF { const char* name; SQFUNCTION fn; };
    static const FF rootFns[] = {
        { "enableModule",     &sqEnableModule },
        { "toggleModule",     &sqToggleModule },
        { "isModuleEnabled",  &sqIsModuleEnabled },
        { "moduleNames",      &moduleNames },
        { "get",              &globalGet },
        { "set",              &globalSet },
        { "notify",           &notify },
        { "log",              &logMsg },
        { "screenWidth",      &screenWidth },
        { "screenHeight",     &screenHeight },
        { "fps",              &fps },
        { "time",             &timeMs },
        { "color",            &makeColor },
        { "onDraw",           &addDrawCallback },
        { "onTick",           &addTickCallback },
        { "off",              &removeCallback },
            { "findClass",    &findClass},
    };
    for (auto& f : rootFns) {
        sq_pushstring(v, f.name, -1);
        sq_newclosure(v, f.fn, 0);
        sq_newslot(v, -3, SQFalse);
    }

    sq_pushstring(v, "VERSION", -1);
    sq_pushstring(v, "0.2.0", -1);
    sq_newslot(v, -3, SQFalse);

    sq_pushstring(v, "draw", -1);
    sq_newtable(v);
    static const FF drawFns[] = {
        { "text",             &drawText },
        { "rect",             &drawRect },
        { "rectFilled",       &drawRectFilled },
        { "line",             &drawLine },
        { "circle",           &drawCircle },
        { "circleFilled",     &drawCircleFilled },
        { "triangle",         &drawTriangle },
        { "triangleFilled",   &drawTriangleFilled },
        { "polyline",         &drawPolyline },
    };
    for (auto& f : drawFns) {
        sq_pushstring(v, f.name, -1);
        sq_newclosure(v, f.fn, 0);
        sq_newslot(v, -3, SQFalse);
    }
    sq_newslot(v, -3, SQFalse);

    sq_newslot(v, -3, SQFalse);
    sq_pop(v, 1);
}

}
