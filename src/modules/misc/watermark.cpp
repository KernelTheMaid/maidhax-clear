#include "modules/misc/watermark.hpp"
#include "core/module_registry.hpp"
#include "core/backend/app.hpp"
#include "account/account.hpp"
#include "game/gameFuncs.hpp"
#include "game/il2cpp_oop.hpp"
#include "ui/fonts.hpp"
#include "ui/themes/default.hpp"
#include "Includes/log.h"

#include <imgui.h>
#include <algorithm>
#include <cfloat>
#include <cstring>

std::string_view Watermark::name() const noexcept { return "Watermark"; }
std::string_view Watermark::category() const noexcept { return "Misc"; }
int Watermark::page() const noexcept { return 1; }

namespace {
constexpr float kPad = 12.0f;
constexpr float kIcon = 48.0f;
constexpr float kGap = 12.0f;
constexpr float kRounding = 14.0f;
constexpr float kMargin = 18.0f;
constexpr float kLineSpacing = 5.0f;
constexpr float kSmallSpacing = 3.0f;
constexpr float kTitleSize = 28.0f;
constexpr float kSmallSize = 21.0f;
constexpr float kMaxTextW = 300.0f;

// первый иероглиф названия мода (メイドハックス)
constexpr const char* kGlyph = "\xE3\x83\xA1";

const ImVec4 kTextColor    = ImVec4(0.96f, 0.96f, 0.96f, 1.00f);
const ImVec4 kTextDimColor = ImVec4(0.60f, 0.60f, 0.63f, 1.00f);

// internal = nonroot, external = root
const char* buildKind() {
    return std::strcmp(hx::backendName(), "external") == 0 ? "root" : "nonroot";
}

ImVec2 textSize(const char* s, float size) {
    return ImGui::GetFont()->CalcTextSizeA(size, FLT_MAX, 0.0f, s);
}

void drawText(ImDrawList* dl, const ImVec2& pos, float size, ImU32 col, const char* s) {
    dl->AddText(ImGui::GetFont(), size, pos, col, s);
}

// обрезаем длинные строки с "…", чтобы вотермарк не разъезжался
std::string ellipsize(const std::string& s, float size, float maxW) {
    if (textSize(s.c_str(), size).x <= maxW) return s;
    std::string out = s;
    while (!out.empty()) {
        while (!out.empty() && (out.back() & 0xC0) == 0x80) out.pop_back(); // не рвём UTF-8
        if (out.empty()) break;
        out.pop_back();
        std::string candidate = out + "\xE2\x80\xA6";
        if (textSize(candidate.c_str(), size).x <= maxW) return candidate;
    }
    return out;
}
} // namespace

bool Watermark::initApi() {
    if (apiReady_) return true;
    if (!il2cpp_domain_get || !il2cpp_domain_assembly_open || !il2cpp_assembly_get_image ||
        !il2cpp_class_from_name || !il2cpp_class_get_method_from_name || !il2cpp_runtime_invoke)
        return false;
    void* domain = il2cpp_domain_get();
    if (!domain) return false;
    IL2CPP::ensureAttached();

    auto openImage = [&](const char* n) -> void* {
        void* a = il2cpp_domain_assembly_open(domain, n);
        return a ? il2cpp_assembly_get_image(a) : nullptr;
    };
    void* punImage    = openImage("PhotonUnityNetworking");
    void* realtimeImg = openImage("PhotonRealtime");
    if (!punImage || !realtimeImg) return false;

    photonNetworkClass_ = il2cpp_class_from_name(punImage, "Photon.Pun", "PhotonNetwork");
    roomClass_          = il2cpp_class_from_name(realtimeImg, "Photon.Realtime", "Room");
    if (!photonNetworkClass_ || !roomClass_) return false;

    miGetCurrentRoom_ = il2cpp_class_get_method_from_name(photonNetworkClass_, "get_CurrentRoom", 0);
    miRoomGetName_    = il2cpp_class_get_method_from_name(roomClass_, "get_Name", 0);
    if (!miGetCurrentRoom_ || !miRoomGetName_) return false;

    apiReady_ = true;
    LOGI("Watermark: API ready");
    return true;
}

void Watermark::refreshRoom() {
    if (!showRoom_) return;
    if (!roomName_.empty() && (frame_ % 60) != 0) return;
    if (!initApi()) return;

    void* exc = nullptr;
    void* room = il2cpp_runtime_invoke(miGetCurrentRoom_, nullptr, nullptr, &exc);
    if (exc || !room) { roomName_.clear(); return; }

    exc = nullptr;
    void* name = il2cpp_runtime_invoke(miRoomGetName_, room, nullptr, &exc);
    roomName_ = (!exc && name) ? Il2CppStringToUtf8(name) : std::string();
}

void Watermark::onDrawList(ImDrawList* dl) {
    if (!dl) return;
    ++frame_;
    refreshRoom();

    // цвета из активной темы модменю (как в Eternity: card = bg+0.04, border = accent*0.3)
    ImVec4 bg     = activeTheme ? activeTheme->bg     : ImVec4(0.055f, 0.055f, 0.055f, 1.0f);
    ImVec4 accent = activeTheme ? activeTheme->accent : ImVec4(0.98f, 0.56f, 0.64f, 1.0f);
    ImVec4 cardBg = ImVec4(bg.x + 0.04f, bg.y + 0.04f, bg.z + 0.04f, 0.97f);
    ImVec4 border = ImVec4(accent.x * 0.3f, accent.y * 0.3f, accent.z * 0.3f, 1.0f);
    ImU32 textCol   = ImGui::ColorConvertFloat4ToU32(kTextColor);
    ImU32 textDim   = ImGui::ColorConvertFloat4ToU32(kTextDimColor);
    ImU32 accentCol = ImGui::ColorConvertFloat4ToU32(accent);

    std::string title = std::string("maidhax ") + hx::kVersion;
    const char* kind = buildKind();

    // имя аккаунта чита; пустое = строку не рисуем вообще
    std::string account = showAccount_ ? account::name() : std::string();
    if (!account.empty()) account = ellipsize(account, kSmallSize, kMaxTextW);

    std::string room;
    if (showRoom_ && !roomName_.empty())
        room = "Room: " + ellipsize(roomName_, kSmallSize, kMaxTextW);

    ImVec2 titleS = textSize(title.c_str(), kTitleSize);
    ImVec2 kindS  = textSize(kind, kSmallSize);
    float accountW = account.empty() ? 0.0f : textSize(account.c_str(), kSmallSize).x;
    float roomW    = room.empty()    ? 0.0f : textSize(room.c_str(),    kSmallSize).x;
    float smallH   = textSize("Ig", kSmallSize).y;

    float titleLineH = std::max(titleS.y, kindS.y + 8.0f);
    int smallLines = (account.empty() ? 0 : 1) + (room.empty() ? 0 : 1);
    float textH = titleLineH;
    if (smallLines) {
        textH += kLineSpacing + smallLines * smallH + (smallLines - 1) * kSmallSpacing;
    }
    float textW = std::max({titleS.x + 10.0f + kindS.x + 14.0f, accountW, roomW});

    float w = kPad + kIcon + kGap + textW + kPad;
    float h = std::max(kIcon, textH) + kPad * 2.0f;

    ImGuiIO& io = ImGui::GetIO();
    float px = (position_ == 1) ? (io.DisplaySize.x - w) * 0.5f
                                : (io.DisplaySize.x - w - kMargin);
    ImVec2 pos(px, kMargin);
    ImVec2 posMax(pos.x + w, pos.y + h);

    dl->AddRectFilled(pos, posMax, ImGui::ColorConvertFloat4ToU32(cardBg), kRounding);
    dl->AddRect(pos, posMax, ImGui::ColorConvertFloat4ToU32(border), kRounding, 0, 1.0f);

    // квадратик с мягкими углами + первый иероглиф названия
    ImVec2 iconMin(pos.x + kPad, pos.y + (h - kIcon) * 0.5f);
    ImVec2 iconMax(iconMin.x + kIcon, iconMin.y + kIcon);
    dl->AddRectFilled(iconMin, iconMax, accentCol, kRounding);
    if (mplusLogoF) {
        ImVec2 gs = mplusLogoF->CalcTextSizeA(45.0f, FLT_MAX, 0.0f, kGlyph);
        dl->AddText(mplusLogoF, 45.0f,
                    ImVec2(iconMin.x + (kIcon - gs.x) * 0.5f, iconMin.y + (kIcon - gs.y) * 0.5f),
                    IM_COL32(255, 255, 255, 255), kGlyph);
    }

    float tx = iconMax.x + kGap;
    float ty = pos.y + (h - textH) * 0.5f;

    drawText(dl, ImVec2(tx, ty), kTitleSize, textCol, title.c_str());

    // бейдж nonroot/root
    float pillH = kindS.y + 8.0f;
    float pillY = ty + (titleLineH - pillH) * 0.5f;
    float pillX = tx + titleS.x + 10.0f;
    dl->AddRectFilled(ImVec2(pillX, pillY),
                      ImVec2(pillX + kindS.x + 12.0f, pillY + pillH),
                      accentCol, 8.0f);
    drawText(dl, ImVec2(pillX + 6.0f, pillY + 4.0f), kSmallSize,
             ImGui::ColorConvertFloat4ToU32(bg), kind);

    ty += titleLineH;
    if (!account.empty()) {
        ty += kLineSpacing;
        drawText(dl, ImVec2(tx, ty), kSmallSize, textDim, account.c_str());
        ty += smallH;
    }
    if (!room.empty()) {
        ty += (account.empty() ? kLineSpacing : kSmallSpacing);
        drawText(dl, ImVec2(tx, ty), kSmallSize, textDim, room.c_str());
    }
}

void Watermark::onRender() {
    const char* posItems[] = { "Right", "Center" };
    ImGui::Combo("Position", &position_, posItems, IM_ARRAYSIZE(posItems));

    ImGui::Checkbox("Show account", &showAccount_);
    ImGui::Checkbox("Show room", &showRoom_);
    if (showRoom_ && !roomName_.empty())
        ImGui::TextDisabled("Current room: %s", roomName_.c_str());
}

REGISTER_MODULE(Watermark)
