#include "core/module.hpp"
#include "core/module_registry.hpp"
#include "Includes/log.h"
#include <imgui.h>
#include "ui/notifications/notification_manager.hpp"
#include "modules/misc/nameHook.hpp"
#include "Includes/utils.h"
#include "game/gameFuncs.hpp"
#include <cstdio>

std::string_view nameHook::name() const noexcept { return "Name Hook"; }
std::string_view nameHook::category() const noexcept { return "Misc"; }

static float clamp01(float v) { return v < 0.0f ? 0.0f : (v > 1.0f ? 1.0f : v); }

static std::string hexOf(const float* c) {
    char b[8];
    std::snprintf(b, sizeof b, "%02X%02X%02X",
        (int)(clamp01(c[0]) * 255.0f + 0.5f),
        (int)(clamp01(c[1]) * 255.0f + 0.5f),
        (int)(clamp01(c[2]) * 255.0f + 0.5f));
    return b;
}

// следующая позиция после одного символа (UTF-8-aware)
static size_t nextChar(const std::string& s, size_t i) {
    ++i;
    while (i < s.size() && ((unsigned char)s[i] & 0xC0) == 0x80) ++i;
    return i;
}

static void fillCol(nameHook::Seg& s, const float* c) {
    s.plain = false;
    for (int i = 0; i < 3; ++i) s.c[i] = c[i];
}

std::vector<nameHook::Seg> nameHook::buildSegs() const {
    std::vector<Seg> segs;

    if (!clanTag.empty()) {
        Seg tag;
        tag.plain = true;
        tag.text  = clanTag + " | ";
        if (style == 1) {
            float c[3] = { nickCol[0] * 0.62f, nickCol[1] * 0.62f, nickCol[2] * 0.62f };
            fillCol(tag, c);
        } else if (style == 2) {
            float c[3] = { gradA[0] * 0.62f, gradA[1] * 0.62f, gradA[2] * 0.62f };
            fillCol(tag, c);
        }
        segs.push_back(std::move(tag));
    }

    if (style == 0) {
        Seg s; s.plain = true; s.text = nameP;
        if (!s.text.empty()) segs.push_back(std::move(s));
        return segs;
    }

    if (style == 1) {
        Seg s; s.text = nameP;
        fillCol(s, nickCol);
        if (!s.text.empty()) segs.push_back(std::move(s));
        return segs;
    }

    // ---- градиент ----
    int chars = 0;
    for (size_t i = 0; i < nameP.size(); ) { i = nextChar(nameP, i); ++chars; }
    if (!chars) return segs;

    int step = gradStep < 1 ? 1 : gradStep;
    int chunks = (chars + step - 1) / step;
    if (chunks < 2) {
        Seg s; s.text = nameP;
        fillCol(s, gradA);
        segs.push_back(std::move(s));
        return segs;
    }

    int ci = 0;
    for (size_t i = 0; i < nameP.size(); ) {
        size_t j = i;
        int taken = 0;
        while (j < nameP.size() && taken < step) { j = nextChar(nameP, j); ++taken; }
        float t = (float)ci / (float)(chunks - 1);
        Seg s;
        s.text = nameP.substr(i, j - i);
        float c[3];
        for (int k = 0; k < 3; ++k) c[k] = gradA[k] + (gradB[k] - gradA[k]) * t;
        fillCol(s, c);
        segs.push_back(std::move(s));
        i = j;
        ++ci;
    }
    return segs;
}

std::string nameHook::toRichText(const std::vector<Seg>& segs) const {
    std::string out;
    for (const auto& s : segs) {
        if (!s.plain) out += "<color=#" + hexOf(s.c) + ">";
        out += s.text;
        if (!s.plain) out += "</color>";
    }
    return out;
}

void nameHook::drawPreview(const std::vector<Seg>& segs) const {
    ImGui::TextDisabled("Preview:");
    ImGui::SameLine();
    for (size_t i = 0; i < segs.size(); ++i) {
        const Seg& s = segs[i];
        if (!s.plain)
            ImGui::PushStyleColor(ImGuiCol_Text,
                ImVec4(clamp01(s.c[0]), clamp01(s.c[1]), clamp01(s.c[2]), 1.0f));
        ImGui::TextUnformatted(s.text.c_str());
        if (!s.plain) ImGui::PopStyleColor();
        if (i + 1 < segs.size()) ImGui::SameLine(0, 0);
    }
}

void nameHook::onRender() {
    ImGui_InputTextAndroid("Name", &nameP);

    const char* styles[] = { "Default", "Solid color", "Gradient" };
    ImGui::Combo("Style", &style, styles, 3);
    if (style == 1) {
        ImGui::ColorEdit3("Nick color", nickCol, ImGuiColorEditFlags_NoInputs);
    } else if (style == 2) {
        ImGui::ColorEdit3("From", gradA, ImGuiColorEditFlags_NoInputs);
        ImGui::SameLine();
        ImGui::ColorEdit3("To", gradB, ImGuiColorEditFlags_NoInputs);
        ImGui::SliderInt("Gradient step", &gradStep, 1, 4, "%d chars/segment");
    }

    ImGui_InputTextAndroid("Clan tag", &clanTag);

    auto segs = buildSegs();
    if (!segs.empty()) drawPreview(segs);

    if (ImGui::Button("Set")) {
        void* lp = get_localServerPlayer();
        if (!lp) {
            return;
        }
        set_nick(monoStringfy(toRichText(segs)));
    }

    if (ImGui::Button("Debug Name")) {
        NotificationManager::get().add(Il2CppStringToUtf8(get_nick()));
    }
}

REGISTER_MODULE(nameHook)
