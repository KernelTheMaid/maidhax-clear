#include "ui/config/value_capture.hpp"

namespace maidhax {

namespace {

enum class Mode { None, Save, Scan, Apply };

Mode               g_mode = Mode::None;
CapturedMap*       g_sink = nullptr;
const CapturedMap* g_feed = nullptr;

void store(CapturedMap& sink, const char* label, CapType type, const void* p) {
    CapturedValue v;
    v.type = type;
    switch (type) {
        case CapType::Bool:   v.b = *static_cast<const bool*>(p); break;
        case CapType::Int:    v.i = static_cast<long long>(*static_cast<const int*>(p)); break;
        case CapType::Float:  v.f = static_cast<double>(*static_cast<const float*>(p)); break;
        case CapType::Float2:
        case CapType::Float3:
        case CapType::Float4: {
            const float* a = static_cast<const float*>(p);
            int n = (type == CapType::Float2) ? 2 : (type == CapType::Float3) ? 3 : 4;
            for (int k = 0; k < n; ++k) v.arr[k] = a[k];
            break;
        }
        case CapType::String: v.s = *static_cast<const std::string*>(p); break;
        default: return;
    }
    sink[label] = std::move(v);
}

void applyTo(void* p, CapType type, const CapturedValue& v) {
    switch (type) {
        case CapType::Bool:   *static_cast<bool*>(p) = v.b; break;
        case CapType::Int:    *static_cast<int*>(p) = static_cast<int>(v.i); break;
        case CapType::Float:  *static_cast<float*>(p) = static_cast<float>(v.f); break;
        case CapType::Float2:
        case CapType::Float3:
        case CapType::Float4: {
            float* a = static_cast<float*>(p);
            int n = (type == CapType::Float2) ? 2 : (type == CapType::Float3) ? 3 : 4;
            for (int k = 0; k < n; ++k) a[k] = v.arr[k];
            break;
        }
        case CapType::String: *static_cast<std::string*>(p) = v.s; break;
        default: break;
    }
}

} // namespace

void capture_record(const char* label, CapType type, void* ptr) {
    if (!label || !ptr || type == CapType::Unknown || g_mode == Mode::None)
        return;

    switch (g_mode) {
        case Mode::Save:
            if (g_sink) store(*g_sink, label, type, ptr);
            break;
        case Mode::Scan:
            if (g_feed) {
                auto it = g_feed->find(label);
                if (it != g_feed->end() && it->second.type == type)
                    applyTo(ptr, type, it->second);
            }
            if (g_sink) {
                // при переборе веток добавляем только новые label — реальные
                // значения текущего состояния остаются из первого прохода
                if (g_sink->find(label) == g_sink->end())
                    store(*g_sink, label, type, ptr);
            }
            break;
        case Mode::Apply:
            if (g_feed) {
                auto it = g_feed->find(label);
                if (it != g_feed->end() && it->second.type == type)
                    applyTo(ptr, type, it->second);
            }
            break;
        default:
            break;
    }
}

bool capture_force_open_nodes() {
    return g_mode != Mode::None;
}

ValueCaptureSession::ValueCaptureSession(Purpose purpose, CapturedMap* sink, const CapturedMap* feed) {
    g_mode = (purpose == Save) ? Mode::Save
           : (purpose == Scan) ? Mode::Scan
                               : Mode::Apply;
    g_sink = sink;
    g_feed = feed;
}

ValueCaptureSession::~ValueCaptureSession() {
    g_mode = Mode::None;
    g_sink = nullptr;
    g_feed = nullptr;
}

} // namespace maidhax
