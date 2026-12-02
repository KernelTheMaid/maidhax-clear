#include "modules/misc/flight.hpp"
#include "core/module_registry.hpp"
#include "game/gameFuncs.hpp"
#include "game/il2cpp_oop.hpp"
#include "Includes/log.h"
#include <imgui.h>
#include <algorithm>
#include <cctype>
#include <cmath>
#include <cinttypes>
#include <cstdio>
#include <string>
#include <unordered_map>

namespace {

struct MemRegion { uintptr_t start; uintptr_t end; };

std::mutex g_cacheMx;

std::vector<MemRegion>& readableCache() {
    static std::vector<MemRegion> regions;
    return regions;
}

void refreshReadable() {
    auto& regions = readableCache();
    regions.clear();
    FILE* fp = fopen("/proc/self/maps", "r");
    if (!fp) return;
    char line[512];
    while (fgets(line, sizeof(line), fp)) {
        uint64_t s = 0, e = 0;
        char perms[8] = {0};
        if (sscanf(line, "%" SCNx64 "-%" SCNx64 " %7s", &s, &e, perms) == 3 && perms[0] == 'r')
            regions.push_back({(uintptr_t)s, (uintptr_t)e});
    }
    fclose(fp);
}

bool isReadable(uintptr_t addr, size_t len) {
    static uint32_t calls = 0;
    if (++calls % 64 == 1 || readableCache().empty()) refreshReadable();
    for (const auto& r : readableCache())
        if (addr >= r.start && addr + len <= r.end) return true;
    return false;
}

bool readPtrAt(uintptr_t obj, uintptr_t off, void** out) {
    if (!obj || !isReadable(obj + off, sizeof(void*))) return false;
    *out = *reinterpret_cast<void**>(obj + off);
    return true;
}

bool readFloatAt(uintptr_t obj, uintptr_t off, float* out) {
    if (!obj || !isReadable(obj + off, sizeof(float))) return false;
    *out = *reinterpret_cast<float*>(obj + off);
    return true;
}

bool cachedPtrValid(void* obj) {
    if (!obj) return false;
    void* cached = nullptr;
    return readPtrAt(reinterpret_cast<uintptr_t>(obj), 0x10, &cached) && cached;
}

std::string toLower(const char* s) {
    std::string out = s ? s : "";
    std::transform(out.begin(), out.end(), out.begin(),
                   [](unsigned char ch) { return (char)std::tolower(ch); });
    return out;
}

bool contains(const std::string& low, const char* subLower) {
    return low.find(subLower) != std::string::npos;
}

// Класс объекта (первое слово il2cpp-объекта).
void* klassOf(void* obj) {
    if (!obj || !isReadable(reinterpret_cast<uintptr_t>(obj), sizeof(void*))) return nullptr;
    return *reinterpret_cast<void**>(obj);
}

// ---- по float-полю значения у класса оси (VirtualAxis и т.п.) ----
std::unordered_map<void*, int>& axisValueOffsetCache() {
    static std::unordered_map<void*, int> cache;
    return cache;
}

int axisValueOffset(void* axis) {
    void* k = klassOf(axis);
    if (!k || !il2cpp_class_get_fields || !il2cpp_field_get_type || !il2cpp_type_get_name)
        return 0x18;

    {
        std::lock_guard<std::mutex> l(g_cacheMx);
        auto it = axisValueOffsetCache().find(k);
        if (it != axisValueOffsetCache().end()) return it->second;
    }

    int off = -1;
    void* iter = nullptr;
    while (void* f = il2cpp_class_get_fields(k, &iter)) {
        const char* tn = il2cpp_type_get_name(il2cpp_field_get_type(f));
        bool isFloat = tn && (contains(toLower(tn), "single") || contains(toLower(tn), "float"));
        if (tn && il2cpp_free) il2cpp_free((void*)tn);
        if (!isFloat) continue;
        off = il2cpp_field_get_offset(f);
        break;
    }
    if (off < 0) off = 0x18;

    std::lock_guard<std::mutex> l(g_cacheMx);
    axisValueOffsetCache()[k] = off;
    return off;
}

// ---- поиск полей-осей в классе джойстика ----
using AxisPair = std::pair<void*, void*>;   // (FieldInfo* horizontal, FieldInfo* vertical)

std::unordered_map<void*, AxisPair>& joystickFieldsCache() {
    static std::unordered_map<void*, AxisPair> cache;
    return cache;
}

AxisPair discoverJoystickFields(void* klass) {
    AxisPair result{nullptr, nullptr};
    if (!klass || !il2cpp_class_get_fields || !il2cpp_field_get_type || !il2cpp_type_get_name)
        return result;

    void* fallbackH = nullptr;
    void* fallbackV = nullptr;
    void* iter = nullptr;
    while (void* f = il2cpp_class_get_fields(klass, &iter)) {
        const char* tnRaw = il2cpp_type_get_name(il2cpp_field_get_type(f));
        std::string tn = tnRaw ? tnRaw : "";
        if (tnRaw && il2cpp_free) il2cpp_free((void*)tnRaw);
        if (contains(toLower(tn.c_str()), "[")) continue;   // массивы/списки не трогаем

        if (!contains(toLower(tn.c_str()), "axis") && !contains(toLower(tn.c_str()), "virtual"))
            continue;

        const char* fnRaw = il2cpp_field_get_name ? il2cpp_field_get_name(f) : nullptr;
        std::string fn = fnRaw ? fnRaw : "";
        std::string low = toLower(fn.c_str());

        if (contains(low, "hor"))      result.first = f;
        else if (contains(low, "ver")) result.second = f;
        else if (!fallbackH)           fallbackH = f;
        else if (!fallbackV)           fallbackV = f;
    }

    if (!result.first)  result.first = fallbackH;
    if (!result.second) result.second = fallbackV;
    return result;
}

} // namespace

// ======================= FlightState =======================

FlightState& FlightState::get() {
    static FlightState s;
    return s;
}

void FlightState::rememberJoystick(void* instance) {
    if (!instance || !isReadable(reinterpret_cast<uintptr_t>(instance), 0xA0)) return;

    IL2CPP::ensureAttached();

    void* h = nullptr;
    void* v = nullptr;

    void* k = klassOf(instance);
    if (k) {
        AxisPair fields;
        {
            std::lock_guard<std::mutex> l(g_cacheMx);
            auto it = joystickFieldsCache().find(k);
            if (it != joystickFieldsCache().end()) {
                fields = it->second;
            } else {
                fields = discoverJoystickFields(k);
                joystickFieldsCache()[k] = fields;
            }
        }
        if (fields.first && fields.second && il2cpp_field_get_value) {
            il2cpp_field_get_value(instance, fields.first, &h);
            il2cpp_field_get_value(instance, fields.second, &v);
        }
    }

    if (!h || !v) {
        if (!readPtrAt(reinterpret_cast<uintptr_t>(instance), 0x90, &h) ||
            !readPtrAt(reinterpret_cast<uintptr_t>(instance), 0x98, &v))
            return;
    }
    if (!h || !v) return;
    if (!isReadable(reinterpret_cast<uintptr_t>(h), 0x1C) ||
        !isReadable(reinterpret_cast<uintptr_t>(v), 0x1C))
        return;

    std::lock_guard<std::mutex> l(mx_);
    if (instance != joystick_) {
        joystick_ = instance;
        captures_++;
        LOGD("[Flight] joystick captured: %p", instance);
    }
    horizontal_ = h;
    vertical_ = v;
}

void* FlightState::horizontal() {
    std::lock_guard<std::mutex> l(mx_);
    return horizontal_;
}

void* FlightState::vertical() {
    std::lock_guard<std::mutex> l(mx_);
    return vertical_;
}

int FlightState::captures() {
    std::lock_guard<std::mutex> l(mx_);
    return captures_;
}

float FlightState::axisInput(void* axis) {
    if (!axis) return 0.f;
    int off = axisValueOffset(axis);
    float v = 0.f;
    if (!readFloatAt(reinterpret_cast<uintptr_t>(axis), (uintptr_t)off, &v)) return 0.f;
    return (v > 0.f ? 1.f : -1.f) *
           std::max(0.f, (std::min(1.f, std::fabs(v)) - 0.07f) / 0.93f);
}

// ======================= Flight =======================

bool Flight::resolvePlayer() {
    if (cachedPtrValid(ccc_)) return true;

    ccc_ = nullptr;
    rigidbody_ = nullptr;
    if (resolveCooldown_-- > 0) return false;
    resolveCooldown_ = 60;

    IL2CPP::ensureAttached();
    for (const char* typeName : {"CustomCharacterController", "S3D.CustomCharacterController"}) {
        for (auto& c : IL2CPP::ToVector(IL2CPP::findObjectsOfType(typeName))) {
            if (!c.valid() || !cachedPtrValid(c.get())) continue;

            IL2CPP::Object cam = c.getField("playerCamera");
            if (!cam.valid()) {
                void* raw = nullptr;
                if (readPtrAt(reinterpret_cast<uintptr_t>(c.get()), 0xB8, &raw)) cam = IL2CPP::Object(raw);
            }

            if (cam.valid()) {
                void* camT = get_Transform(cam.get());
                void* cur = get_curCamera();
                if (camT && cur && camT == get_Transform(cur)) {
                    ccc_ = c.get();
                    return true;
                }
            }

            for (const char* pn : {"PhotonView", "Photon.PhotonView", "Photon.Pun.PhotonView"}) {
                IL2CPP::Object pv = c.getComponent(pn);
                if (!pv.valid()) continue;
                for (const char* prop : {"get_isMine", "get_IsMine"}) {
                    auto m = pv.getMethod(prop, 0);
                    if (!m.valid()) continue;
                    IL2CPP::Object b = m();
                    if (b.valid() && il2cpp_object_unbox &&
                        *static_cast<bool*>(il2cpp_object_unbox(b.get()))) {
                        ccc_ = c.get();
                        return true;
                    }
                }
            }
        }
    }
    return false;
}

bool Flight::ensureRigidbody(void* ccc) {
    if (cachedPtrValid(rigidbody_)) return true;
    rigidbody_ = nullptr;

    IL2CPP::Object rb = IL2CPP::Object(ccc).getGameObject().getComponent("UnityEngine.Rigidbody");
    if (!rb.valid() || !cachedPtrValid(rb.get())) return false;
    rigidbody_ = rb.get();
    return true;
}

void Flight::onTick() {
    resolvePlayer();
}

void Flight::applyVelocity() {
    if (!isEnabled()) return;
    physicsTicks++;
    if (!cachedPtrValid(ccc_)) return;

    FlightState& state = FlightState::get();
    float x = state.axisInput(state.horizontal());
    float y = state.axisInput(state.vertical());

    // Не трогаем rigidbody, когда полёт не двигает — иначе тормозим ходьбу/падение.
    if (x == 0.f && y == 0.f && flyAxis == 0.f) return;

    if (!ensureRigidbody(ccc_)) return;

    IL2CPP::Object cam = IL2CPP::Object(ccc_).getField("playerCamera");
    if (!cam.valid()) {
        void* raw = nullptr;
        if (readPtrAt(reinterpret_cast<uintptr_t>(ccc_), 0xB8, &raw)) cam = IL2CPP::Object(raw);
    }
    if (!cam.valid() || !cachedPtrValid(cam.get())) return;

    ::Quaternion q = cam.getRotation();
    float fx = 2.f * (q.x * q.z + q.w * q.y);
    float fy = 2.f * (q.y * q.z - q.w * q.x);
    float fz = 1.f - 2.f * (q.x * q.x + q.y * q.y);

    float len = std::sqrt(fx * fx + fy * fy + fz * fz);
    if (!std::isfinite(len) || len < 0.01f) return;
    fx /= len; fy /= len; fz /= len;

    float sx = fz, sz = -fx;
    float sl = std::sqrt(sx * sx + sz * sz);
    if (sl > 0.01f) { sx /= sl; sz /= sl; }
    else            { sx = 1.f; sz = 0.f; }

    Vector3 vel(sx * x * sideSpeed + fx * y * forwardSpeed,
                fy * y * forwardSpeed + flyAxis * liftSpeed,
                sz * x * sideSpeed + fz * y * forwardSpeed);

    auto setVel = IL2CPP::Object(rigidbody_).getMethod("set_velocity", 1);
    if (setVel.valid()) setVel(vel);
}

void Flight::onDisable() {
    if (!ccc_ || !rigidbody_) {
        ccc_ = nullptr;
        rigidbody_ = nullptr;
        return;
    }
    auto setVel = IL2CPP::Object(rigidbody_).getMethod("set_velocity", 1);
    if (setVel.valid()) setVel(Vector3(0.f, 0.f, 0.f));
    ccc_ = nullptr;
    rigidbody_ = nullptr;
    resolveCooldown_ = 0;
    physicsTicks = 0;
}

void Flight::onRender() {
    ImGui::SliderFloat("Fly axis (up/down)", &flyAxis, -1.f, 1.f);
    ImGui::SameLine();
    ImGui::TextDisabled("<- set > 0 to fly up");
    ImGui::SliderFloat("Side speed",   &sideSpeed,    0.f, 30.f);
    ImGui::SliderFloat("Forward speed",&forwardSpeed, 0.f, 30.f);
    ImGui::SliderFloat("Lift speed",   &liftSpeed,    0.f, 20.f);
    ImGui::TextDisabled("Fly: joystick moves horizontally/along camera, slider - up/down");
    ImGui::TextDisabled("Player: %p | RB: %p", ccc_, rigidbody_);
    ImGui::TextDisabled("Joystick captures: %d | Physics ticks: %d",
                        FlightState::get().captures(), physicsTicks.load());
}

REGISTER_MODULE(Flight)
