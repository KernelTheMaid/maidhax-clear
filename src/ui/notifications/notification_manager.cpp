#include "ui/notifications/notification_manager.hpp"
#include <imgui.h>
#include <algorithm>
#include <chrono>
#include <ctime>

#include "ui/sound/sound_manager.hpp"
#include "ui/themes/default.hpp"

static inline float clampf(float v, float lo, float hi) {
    return v < lo ? lo : (v > hi ? hi : v);
}

// Свои монотонные часы: add() зовут из любых потоков, иногда до создания
// ImGui-контекста (auth-тред при провале авторизации) — GImGui->Time там
// недоступен (SEGV по нулевому GImGui), поэтому время не берём из ImGui.
static double nowMonotonic() {
    using namespace std::chrono;
    return duration<double>(steady_clock::now().time_since_epoch()).count();
}

// ---- richtext: <color=#RRGGBB>..</color> / <color=#RRGGBBAA>..</color> (как в Unity) ----
namespace rich {
struct Seg {
    std::string text;
    bool plain = true;
    ImVec4 col = ImVec4(1.0f, 1.0f, 1.0f, 1.0f);
};

static int hexVal(char c) {
    if (c >= '0' && c <= '9') return c - '0';
    if (c >= 'a' && c <= 'f') return c - 'a' + 10;
    if (c >= 'A' && c <= 'F') return c - 'A' + 10;
    return -1;
}

// s[pos] должен быть '#'; читает 6 (RGB) или 8 (RGBA) hex-цифр, двигает pos за число
static bool parseHexColor(const std::string& s, size_t& pos, ImVec4& out) {
    size_t i = pos;
    if (i >= s.size() || s[i] != '#') return false;
    ++i;
    unsigned v = 0;
    int digits = 0;
    while (i < s.size() && digits < 8) {
        int h = hexVal(s[i]);
        if (h < 0) break;
        v = (v << 4) | (unsigned)h;
        ++digits; ++i;
    }
    if (digits != 6 && digits != 8) return false;
    float a = (digits == 8) ? (float)((v >> 0) & 0xFF) / 255.0f : 1.0f;
    unsigned rgb = (digits == 8) ? (v >> 8) : v;
    out = ImVec4(
        (float)((rgb >> 16) & 0xFF) / 255.0f,
        (float)((rgb >> 8) & 0xFF) / 255.0f,
        (float)(rgb & 0xFF) / 255.0f,
        a);
    pos = i;
    return true;
}

static std::vector<Seg> parse(const std::string& s) {
    std::vector<Seg> segs;
    Seg cur;
    size_t i = 0;
    while (i < s.size()) {
        if (s.compare(i, 7, "<color=") == 0) {
            size_t j = i + 7;
            ImVec4 c;
            if (parseHexColor(s, j, c) && j < s.size() && s[j] == '>') {
                size_t close = s.find("</color>", j + 1);
                if (close != std::string::npos) {
                    if (!cur.text.empty()) { segs.push_back(std::move(cur)); cur = Seg(); }
                    Seg t;
                    t.plain = false;
                    t.col = c;
                    t.text = s.substr(j + 1, close - (j + 1));
                    if (!t.text.empty()) segs.push_back(std::move(t));
                    i = close + 8;
                    continue;
                }
            }
        }
        cur.text += s[i];
        ++i;
    }
    if (!cur.text.empty()) segs.push_back(std::move(cur));
    return segs;
}
} // namespace rich

NotificationManager& NotificationManager::get() {
    static NotificationManager instance;
    return instance;
}

ImVec4 NotificationManager::colorForType(NotificationType t) const {
    if (activeTheme) {
        switch (t) {
            case WARNING: return activeTheme->notifWarning;
            case ERROR:   return activeTheme->notifError;
            default:      return activeTheme->notifNotify;
        }
    }
    switch (t) {
        case WARNING: return colorWarning;
        case ERROR:   return colorError;
        default:      return colorNotify;
    }
}

void NotificationManager::add(const std::string& text,
                              NotificationType type,
                              float duration) {
    Notification n;
    n.text = text;
    n.type = type;
    n.color = colorForType(type);
    n.startTime = nowMonotonic();
    n.duration = duration;
    n.fadeInTime = 0.3f;
    n.fadeOutTime = 0.5f;

    {
        std::lock_guard<std::recursive_mutex> lock(m_);
        notifications_.push_back(std::move(n));
        if (notifications_.size() > 20)
            notifications_.erase(notifications_.begin());
    }

    if (playSounds) {
        std::string snd;
        if (activeTheme) {
            switch (type) {
                case WARNING: snd = activeTheme->notifSoundWarning; break;
                case ERROR:   snd = activeTheme->notifSoundError;   break;
                default:      snd = activeTheme->notifSoundNotify;  break;
            }
        }
        if (snd.empty())
            snd = (type == ERROR) ? "error" : (type == WARNING) ? "warning" : "notify";
        SoundManager::get().play(snd);
    }
}

void NotificationManager::clear() {
    std::lock_guard<std::recursive_mutex> lock(m_);
    notifications_.clear();
}

void NotificationManager::render() {
    std::lock_guard<std::recursive_mutex> lock(m_);
    if (notifications_.empty()) return;

    SoundManager::get().update();

    ImDrawList* draw = ImGui::GetForegroundDrawList();
    double now = nowMonotonic();
    float screenWidth = ImGui::GetIO().DisplaySize.x;

    constexpr float kWidth = 400.0f;
    constexpr float kMinHeight = 112.0f;
    constexpr float kTopOffset = 18.0f;
    constexpr float kSpacing = 10.0f;
    constexpr float kPaddingX = 16.0f;
    constexpr float kPaddingTop = 16.0f;
    constexpr float kBarHeight = 8.0f;

    int endIdx = (int)notifications_.size();
    if (mode_ == MODE_QUEUE) endIdx = std::min(endIdx, 1);

    for (int i = 0; i < endIdx; ++i) {
        auto& n = notifications_[i];
        float age = now - n.startTime;

        if (age > n.duration + n.fadeOutTime) {
            notifications_.erase(notifications_.begin() + i);
            --i; --endIdx;
            continue;
        }

        float alpha = 1.0f;
        if (age < n.fadeInTime)         alpha = age / n.fadeInTime;
        else if (age > n.duration)      alpha = 1.0f - (age - n.duration) / n.fadeOutTime;
        alpha = clampf(alpha, 0.0f, 1.0f);
        if (alpha < 0.01f) continue;

        // Title = первая строка, body = остальное.
        // Если \n нет — title по типу, body = весь текст.
        std::string title;
        std::string body;

        size_t newline = n.text.find('\n');
        if (newline != std::string::npos) {
            title = n.text.substr(0, newline);
            body = n.text.substr(newline + 1);
        } else {
            title = (n.type == WARNING) ? "Warning" :
                    (n.type == ERROR)   ? "Error"   : "Notification";
            body = n.text;
        }

        ImVec2 titleSize = ImGui::CalcTextSize(title.c_str());
        ImVec2 bodySize = ImGui::CalcTextSize(body.c_str(), nullptr, false, kWidth - kPaddingX * 2.0f);

        float contentHeight = titleSize.y + 5.0f + bodySize.y;
        float notifHeight = std::max(kMinHeight, kPaddingTop + kBarHeight + 10.0f + contentHeight + 14.0f);

        float x;
        float y;

        if (position_ == POS_CENTER) {
            x = (screenWidth - kWidth) * 0.5f;
        } else {
            x = screenWidth - kWidth - 20.0f;
        }

        y = kTopOffset + i * (notifHeight + kSpacing);

        ImVec2 rectMin(x, y);
        ImVec2 rectMax(x + kWidth, y + notifHeight);

        // Цвета из активной темы, fallback на поля менеджера
        std::vector<ImVec4> bgs;
        if (activeTheme && !activeTheme->notifBg.empty())
            bgs = activeTheme->notifBg;
        else
            bgs.push_back(background);
        for (auto& c : bgs) c.w *= alpha;

        ImVec4 bord = activeTheme ? activeTheme->notifBorder : border;
        bord.w *= alpha;

        ImVec4 strip = colorForType(n.type);
        strip.w = alpha;

        if (bgs.size() == 1) {
            draw->AddRectFilled(rectMin, rectMax,
                                ImGui::ColorConvertFloat4ToU32(bgs[0]), 10.0f);
        } else {
            // горизонтальный градиент из notifBg (1+ AddRectFilledMultiColor на кусок)
            int pieces = (int)bgs.size() - 1;
            float seg = kWidth / (float)pieces;
            for (int k = 0; k < pieces; ++k) {
                ImVec2 lo(rectMin.x + seg * k, rectMin.y);
                ImVec2 hi(rectMin.x + seg * (k + 1), rectMax.y);
                draw->AddRectFilledMultiColor(lo, hi,
                    ImGui::ColorConvertFloat4ToU32(bgs[k]),
                    ImGui::ColorConvertFloat4ToU32(bgs[k + 1]),
                    ImGui::ColorConvertFloat4ToU32(bgs[k + 1]),
                    ImGui::ColorConvertFloat4ToU32(bgs[k]));
            }
        }
        draw->AddRect(rectMin, rectMax,
                      ImGui::ColorConvertFloat4ToU32(bord), 10.0f, 0, 1.0f);

        draw->AddRectFilled(
            ImVec2(rectMin.x + 2.0f, rectMin.y),
            ImVec2(rectMax.x - 2.0f, rectMin.y + kBarHeight),
            ImGui::ColorConvertFloat4ToU32(strip),
            6.0f);

        ImVec4 white = ImVec4(1.0f, 1.0f, 1.0f, alpha);

        ImVec2 titlePos(rectMin.x + kPaddingX,
                        rectMin.y + kBarHeight + kPaddingTop);
        draw->AddText(titlePos,
                      ImGui::ColorConvertFloat4ToU32(white),
                      title.c_str());

        ImVec2 bodyPos(rectMin.x + kPaddingX,
                       titlePos.y + titleSize.y + 4.0f);

        std::vector<rich::Seg> segs = rich::parse(body);
        if (segs.empty()) {
            // тело вырезано тегами целиком
            segs.push_back(rich::Seg());
        }
        if (segs.size() == 1 && segs[0].plain) {
            draw->AddText(bodyPos,
                          ImGui::ColorConvertFloat4ToU32(white),
                          body.c_str());
        } else {
            float tx = bodyPos.x;
            for (const auto& sg : segs) {
                ImVec4 c = sg.plain ? white : sg.col;
                if (!sg.plain) c.w = clampf(sg.col.w, 0.0f, 1.0f) * alpha;
                draw->AddText(ImVec2(tx, bodyPos.y),
                              ImGui::ColorConvertFloat4ToU32(c),
                              sg.text.c_str());
                tx += ImGui::CalcTextSize(sg.text.c_str()).x;
            }
        }
    }
}
