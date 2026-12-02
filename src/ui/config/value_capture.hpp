#pragma once
#include "ui/config/capture_hooks.hpp"
#include <map>
#include <string>

namespace maidhax {

// Снимок значения одного виджета (label -> значение).
struct CapturedValue {
    CapType     type = CapType::Unknown;
    bool        b = false;
    long long   i = 0;
    double      f = 0.0;
    float       arr[4] = { 0.f, 0.f, 0.f, 0.f };
    std::string s;
};

using CapturedMap = std::map<std::string, CapturedValue>;

// RAII-сессия захвата. Живёт только внутри одного offscreen-рендера onRender
// модуля — указатели используются сразу и нигде не хранятся.
class ValueCaptureSession {
public:
    enum Purpose {
        Save,   // снимать снимки значений в sink (перезапись)
        Scan,   // feed-подача + сбор ТОЛЬКО новых значений (перебор веток UI)
        Apply,  // проталкивать значения из feed в переменные виджетов
    };

    ValueCaptureSession(Purpose purpose, CapturedMap* sink, const CapturedMap* feed);
    ~ValueCaptureSession();

    ValueCaptureSession(const ValueCaptureSession&) = delete;
    ValueCaptureSession& operator=(const ValueCaptureSession&) = delete;
};

} // namespace maidhax
