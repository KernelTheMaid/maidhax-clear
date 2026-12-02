#include "modules/misc/chatImageSender.hpp"
#include "ui/notifications/notification_manager.hpp"
#include "Includes/log.h"

#include <imgui.h>
#include <cstring>
#include <cmath>
#include <cctype>
#include <algorithm>
#include <chrono>

#include "libs/stb/stb_image.h"

#define IMG_LOG(...)  LOGI("[IMG] " __VA_ARGS__)
#define IMG_ERR(...)  LOGE("[IMG] " __VA_ARGS__)

static uint64_t nowMs() {
    using namespace std::chrono;
    return (uint64_t)duration_cast<milliseconds>(
        steady_clock::now().time_since_epoch()).count();
}

// =====================================================================
// Файлы + утилиты
// =====================================================================
namespace {
    void trimTrailingNewlines(std::string& s) {
        for (;;) {
            while (!s.empty() && (s.back() == '\n' || s.back() == '\r')) s.pop_back();
            if (s.size() >= 3 && s.back() == '>') {
                size_t lt = s.rfind('<');
                if (lt != std::string::npos && s.compare(lt, 2, "</") == 0 &&
                    lt > 0 && (s[lt - 1] == '\n' || s[lt - 1] == '\r')) {
                    s.erase(lt - 1, 1);
                    continue;
                }
            }
            break;
        }
    }
    std::string toLowerStr(std::string s) {
        std::transform(s.begin(), s.end(), s.begin(),
            [](unsigned char c){ return (char)std::tolower(c); });
        return s;
    }
    bool hasExt(const std::string& path, std::initializer_list<const char*> exts) {
        std::string lo = toLowerStr(path);
        for (auto e : exts) {
            size_t el = strlen(e);
            if (lo.size() >= el && lo.compare(lo.size() - el, el, e) == 0) return true;
        }
        return false;
    }

    // UTF-8-safe cut: сдвигает `end` назад до начала символа
    size_t safeUtf8Cut(const std::string& s, size_t start, size_t end) {
        if (end >= s.size()) return s.size();
        while (end > start && (static_cast<unsigned char>(s[end]) & 0xC0) == 0x80)
            --end;
        return end;
    }

    // ---- median cut ----
    struct PalColor { uint8_t r, g, b; };

    void medianCutRec(std::vector<uint32_t>& px, int s, int e,
                      int target, std::vector<PalColor>& out) {
        if (e <= s) return;
        if (target <= 1 || e - s <= 1) {
            uint64_t r = 0, g = 0, b = 0;
            for (int i = s; i < e; ++i) {
                uint32_t c = px[i];
                r += (c >> 16) & 0xFF; g += (c >> 8) & 0xFF; b += c & 0xFF;
            }
            int n = e - s; if (n < 1) n = 1;
            out.push_back({(uint8_t)(r/n), (uint8_t)(g/n), (uint8_t)(b/n)});
            return;
        }
        int rmin=255,rmax=0,gmin=255,gmax=0,bmin=255,bmax=0;
        for (int i = s; i < e; ++i) {
            uint32_t c = px[i];
            int r=(c>>16)&0xFF, g=(c>>8)&0xFF, b=c&0xFF;
            if (r<rmin) rmin=r; if (r>rmax) rmax=r;
            if (g<gmin) gmin=g; if (g>gmax) gmax=g;
            if (b<bmin) bmin=b; if (b>bmax) bmax=b;
        }
        int dr=rmax-rmin, dg=gmax-gmin, db=bmax-bmin;
        int axis  = (dr >= dg && dr >= db) ? 0 : (dg >= db ? 1 : 2);
        int range = axis==0 ? dr : (axis==1 ? dg : db);
        if (range == 0) {
            uint32_t c = px[s];
            out.push_back({(uint8_t)((c>>16)&0xFF),
                           (uint8_t)((c>>8) &0xFF),
                           (uint8_t)( c     &0xFF)});
            return;
        }
        int shift = axis==0 ? 16 : (axis==1 ? 8 : 0);
        std::sort(px.begin()+s, px.begin()+e, [shift](uint32_t a, uint32_t b){
            return ((a >> shift) & 0xFF) < ((b >> shift) & 0xFF);
        });
        int mid = s + (e - s) / 2;
        int left  = target / 2;
        int right = target - left;
        if (left  < 1) left  = 1;
        if (right < 1) right = 1;
        medianCutRec(px, s, mid, left,  out);
        medianCutRec(px, mid, e, right, out);
    }

    std::vector<PalColor> buildPalette(const std::vector<uint32_t>& cells, int n) {
        if (n < 1) n = 1;
        std::vector<PalColor> out;
        out.reserve(n);
        std::vector<uint32_t> copy = cells;
        medianCutRec(copy, 0, (int)copy.size(), n, out);
        return out;
    }

    int nearestPal(const std::vector<PalColor>& pal, int r, int g, int b) {
        int best = 0, bd = 0x7FFFFFFF;
        for (int i = 0; i < (int)pal.size(); ++i) {
            int dr = r - pal[i].r, dg = g - pal[i].g, db = b - pal[i].b;
            int d  = dr*dr + dg*dg + db*db;
            if (d < bd) { bd = d; best = i; }
        }
        return best;
    }

    int countUnique(const std::vector<uint32_t>& cells) {
        std::vector<uint32_t> copy = cells;
        std::sort(copy.begin(), copy.end());
        copy.erase(std::unique(copy.begin(), copy.end()), copy.end());
        return (int)copy.size();
    }

    // ---- sRGB <-> linear: гамма-корректное усреднение цвета ячеек ----
    struct SrgbTables {
        float   toLin[256];
        uint8_t toSrgb[4096];
        SrgbTables() {
            for (int i = 0; i < 256; ++i)
                toLin[i] = std::pow(i / 255.0f, 2.2f);
            for (int j = 0; j < 4096; ++j)
                toSrgb[j] = (uint8_t)std::lround(255.0f * std::pow(j / 4095.0f, 1.0f / 2.2f));
        }
    };
    const SrgbTables& srgb() {
        static SrgbTables t;
        return t;
    }

    // ---- упорядоченный дизеринг (Байер 4x4) ----
    const int kBayer4[16] = {
         0,  8,  2, 10,
        12,  4, 14,  6,
         3, 11,  1,  9,
        15,  7, 13,  5
    };
} // namespace

// =====================================================================
// il2cpp_oop API
// =====================================================================
bool chatImageSender::initApi() {
    if (apiReady) return true;

    IL2CPP::Class k = IL2CPP::getClass("Assembly-CSharp", "", "LogTextManager");
    if (!k.valid()) k = IL2CPP::getClass("Assembly-CSharp", "Sandbox3D.Modes", "LogTextManager");
    if (!k.valid()) k = IL2CPP::getClass("Assembly-CSharp", "Sandbox3D",       "LogTextManager");
    if (!k.valid()) { IMG_ERR("LogTextManager class not found"); return false; }
    lmClass = k;

    lmTypeObj = k.getTypeObject();
    if (!lmTypeObj.valid()) { IMG_ERR("lmTypeObj null"); return false; }

    if (!k.getMethod("DisplayMessage", 6).valid()) {
        IMG_ERR("DisplayMessage(6) not found"); return false;
    }

    objectClass = IL2CPP::getClass("UnityEngine.CoreModule", "UnityEngine", "Object");
    if (!objectClass.valid()) { IMG_ERR("UnityEngine.Object missing"); return false; }

    apiReady = true;
    IMG_LOG("api ready");
    return true;
}

IL2CPP::Object chatImageSender::ensureManager() {
    if (!apiReady || !lmTypeObj.valid()) return {};

    if (!findMi.valid()) {
        struct C { const char* n; int a; };
        static const C cands[] = {
            {"FindObjectOfType",     2}, {"FindObjectOfType",     1},
            {"FindAnyObjectByType",  2}, {"FindFirstObjectByType", 2},
            {"FindAnyObjectByType",  1}, {"FindFirstObjectByType", 1},
        };
        for (auto& c : cands) {
            auto m = objectClass.getMethod(c.n, c.a);
            if (m.valid()) {
                findMi   = m;
                findName = c.n;
                findArgc = c.a;
                IMG_LOG("using Find: %s/%d", c.n, c.a);
                break;
            }
        }
        if (!findMi.valid()) { IMG_ERR("no Find*ByType variant"); return {}; }
    }

    return (findArgc == 2) ? findMi(lmTypeObj, true)
                           : findMi(lmTypeObj);
}

bool chatImageSender::sendMessage(const std::string& msg) {
    if (!initApi()) return false;

    IL2CPP::Object mgr = ensureManager();
    if (!mgr.valid()) { IMG_ERR("LogTextManager not found"); return false; }

    auto display = mgr.getMethod("DisplayMessage", 6);
    if (!display.valid()) { IMG_ERR("DisplayMessage(6) on mgr invalid"); return false; }
    std::string text = msg;
    trimTrailingNewlines(text);
    if (text.empty()) return true;

    void* msgStr   = monoStringfy(text);
    void* tagStr   = monoStringfy("");
    void* startStr = monoStringfy("");
    void* closeStr = monoStringfy("");
    if (!msgStr || !tagStr || !startStr || !closeStr) {
        IMG_ERR("monoStringfy failed"); return false;
    }
    bool localVal = false;
    bool sysVal   = sendAsSystem;
    void* args[6] = { msgStr, tagStr, startStr, closeStr, &localVal, &sysVal };

    void* exc = nullptr;
    il2cpp_runtime_invoke(display.get(), mgr.get(), args, &exc);
    if (exc) { IMG_ERR("DisplayMessage threw"); return false; }
    return true;
}

// =====================================================================
// Split rich-text по тегам + UTF-8 + границы строк
// =====================================================================
std::vector<std::string> chatImageSender::splitMessage(const std::string& msg, int budget) const {
    std::vector<std::string> out;
    if (budget < 500) budget = 500;
    if ((int)msg.size() <= budget) {
        std::string whole = msg;
        trimTrailingNewlines(whole);
        out.push_back(std::move(whole));
        return out;
    }

    auto tagName = [](const std::string& o) -> std::string {
        size_t sp = o.find_first_of("= >");
        return (sp == std::string::npos || sp < 2)
            ? o.substr(1, o.size() - 2)
            : o.substr(1, sp - 1);
    };
    auto closeOne  = [&](const std::string& o) { return "</" + tagName(o) + ">"; };
    auto totalOpen = [](const std::vector<std::string>& v) {
        size_t n = 0; for (auto& t : v) n += t.size(); return n;
    };
    auto totalClose = [&](const std::vector<std::string>& v) {
        size_t n = 0; for (auto& t : v) n += closeOne(t).size(); return n;
    };
    auto closeAll = [&](std::string& s, const std::vector<std::string>& v) {
        for (auto it = v.rbegin(); it != v.rend(); ++it) s += closeOne(*it);
    };

    // проход 1: строки + теги, открытые на начале каждой строки
    struct Line {
        std::string text;
        std::vector<std::string> open;
    };
    std::vector<Line> lines;
    {
        std::vector<std::string> openTags;
        std::vector<std::string> snap;
        size_t i = 0, ls = 0;
        while (i < msg.size()) {
            char c = msg[i];
            if (c == '<') {
                size_t gt = msg.find('>', i + 1);
                if (gt == std::string::npos) { ++i; continue; }
                std::string tag = msg.substr(i, gt - i + 1);
                if (tag.size() >= 3 && tag[1] == '/') {
                    if (!openTags.empty()) openTags.pop_back();
                } else {
                    openTags.push_back(tag);
                }
                i = gt + 1;
            } else if (c == '\n') {
                lines.push_back({ msg.substr(ls, i - ls), snap });
                ++i; ls = i;
                snap = openTags;
            } else {
                ++i;
            }
        }
        if (ls < msg.size())
            lines.push_back({ msg.substr(ls), std::move(snap) });
    }

    auto openStateAfter = [&](size_t j) -> std::vector<std::string> {
        if (j + 1 < lines.size()) return lines[j + 1].open;
        std::vector<std::string> st = lines[j].open;
        const std::string& text = lines[j].text;
        for (size_t i = 0; i < text.size();) {
            if (text[i] == '<') {
                size_t gt = text.find('>', i + 1);
                if (gt == std::string::npos) break;
                std::string tag = text.substr(i, gt - i + 1);
                if (tag.size() >= 3 && tag[1] == '/') {
                    if (!st.empty()) st.pop_back();
                } else {
                    st.push_back(tag);
                }
                i = gt + 1;
            } else {
                ++i;
            }
        }
        return st;
    };

    // проход 2: пакуем целиком строки, граница чанка = граница строки
    std::vector<std::string> openTags;
    std::string cur;
    size_t rowsInChunk = 0;
    int    forcedMidLineCuts = 0;

    auto flush = [&]() {
        if (rowsInChunk > 0) {
            trimTrailingNewlines(cur);
            closeAll(cur, openTags);
            out.push_back(std::move(cur));
        }
        cur.clear();
        rowsInChunk = 0;
    };

    for (size_t j = 0; j < lines.size(); ++j) {
        const std::string& text   = lines[j].text;
        const auto&        openAt = lines[j].open;
        std::vector<std::string> openAfter = openStateAfter(j);

        bool chunkStart = (rowsInChunk == 0);
        bool firstBlank = chunkStart && text.empty();
        size_t sep      = chunkStart ? (firstBlank ? 1 : 0) : 1;
        size_t reopenL  = chunkStart ? totalOpen(openAt) : 0;

        if (cur.size() + sep + reopenL + text.size() + totalClose(openAfter)
                <= (size_t)budget) {
            if (chunkStart) {
                for (auto& t : openAt) cur += t;
                if (firstBlank) cur += '\n';
            } else {
                cur += '\n';
            }
            cur += text;
            openTags = openAfter;
            rowsInChunk = 1;
            continue;
        }

        flush();

        reopenL = totalOpen(openAt);
        if (reopenL + (text.empty() ? 1u : 0u) + text.size() + totalClose(openAfter)
                <= (size_t)budget) {
            for (auto& t : openAt) cur += t;
            if (text.empty()) cur += '\n';
            cur += text;
            openTags = openAfter;
            rowsInChunk = 1;
            continue;
        }

        // ряд длиннее целого бюджета: вынужденный разрез
        ++forcedMidLineCuts;
        openTags = openAt;
        for (auto& t : openAt) cur += t;
        rowsInChunk = 1;

        const std::string& s = text;
        size_t pos = 0;
        while (pos < s.size()) {
            size_t closeL = totalClose(openTags);
            size_t room = (cur.size() + closeL < (size_t)budget)
                        ? (size_t)budget - cur.size() - closeL : 0;
            if (room == 0) {
                flush();
                for (auto& t : openTags) cur += t;
                rowsInChunk = 1;
                continue;
            }

            if (s[pos] == '<') {
                size_t gt = s.find('>', pos + 1);
                if (gt == std::string::npos) { cur += s[pos]; ++pos; continue; }
                std::string tag = s.substr(pos, gt - pos + 1);
                bool isClose = tag.size() >= 3 && tag[1] == '/';
                size_t extra   = isClose ? 0 : closeOne(tag).size();
                size_t closeL2 = totalClose(openTags);
                size_t room2   = (cur.size() + closeL2 + extra <= (size_t)budget)
                               ? (size_t)budget - cur.size() - closeL2 - extra : 0;
                if (tag.size() > room2) {
                    flush();
                    for (auto& t : openTags) cur += t;
                    rowsInChunk = 1;
                    if ((size_t)budget <
                        totalOpen(openTags) + totalClose(openTags) + tag.size() + extra) {
                        cur += tag;
                        pos = gt + 1;
                    }
                    continue;
                }
                if (isClose) {
                    if (!openTags.empty()) openTags.pop_back();
                } else {
                    openTags.push_back(tag);
                }
                cur += tag;
                pos = gt + 1;
                continue;
            }

            size_t nextLt = s.find('<', pos);
            size_t runEnd = (nextLt == std::string::npos) ? s.size() : nextLt;
            size_t take   = std::min(runEnd - pos, room);
            size_t end    = safeUtf8Cut(s, pos, pos + take);
            if (end <= pos) {
                flush();
                for (auto& t : openTags) cur += t;
                rowsInChunk = 1;
                continue;
            }
            cur.append(s, pos, end - pos);
            pos = end;
        }
        flush();
        openTags.clear();
    }
    flush();

    if (forcedMidLineCuts > 0) {
        IMG_LOG("splitMessage: %d forced mid-line cut(s) "
                "(single line longer than budget %d)", forcedMidLineCuts, budget);
    }
    return out;
}

// =====================================================================
// Хелперы рендера
// =====================================================================
void chatImageSender::flattenAlphaInPlace(uint8_t* rgba, size_t n) const {
    uint8_t br = (uint8_t)(bgCol[0] * 255.0f + 0.5f);
    uint8_t bg = (uint8_t)(bgCol[1] * 255.0f + 0.5f);
    uint8_t bb = (uint8_t)(bgCol[2] * 255.0f + 0.5f);
    for (size_t i = 0; i < n; ++i) {
        uint8_t* p = rgba + i * 4;
        uint32_t a = p[3];
        if (a == 255) continue;
        p[0] = (uint8_t)((p[0] * a + br * (255 - a)) / 255);
        p[1] = (uint8_t)((p[1] * a + bg * (255 - a)) / 255);
        p[2] = (uint8_t)((p[2] * a + bb * (255 - a)) / 255);
        p[3] = 255;
    }
}

int chatImageSender::queryScreenWidth() {
    int cached = screenW.load(std::memory_order_relaxed);
    if (cached > 0) return cached;
    if (screenTried.load(std::memory_order_relaxed)) return cached;
    screenTried.store(true, std::memory_order_relaxed);

    IL2CPP::Class sc = IL2CPP::getClass("UnityEngine.CoreModule", "UnityEngine", "Screen");
    if (!sc.valid()) sc = IL2CPP::getClass("UnityEngine.ScreenModule", "UnityEngine", "Screen");
    if (!sc.valid()) { IMG_ERR("Screen class not found"); return 0; }
    auto m = sc.getMethod("get_width", 0);
    if (!m.valid()) { IMG_ERR("Screen.get_width not found"); return 0; }
    IL2CPP::Object r = m();
    if (!r.valid()) { IMG_ERR("Screen.get_width invoke failed"); return 0; }
    int w = *reinterpret_cast<int32_t*>(reinterpret_cast<uintptr_t>(r.get()) + 0x10);
    if (w > 0) {
        screenW.store(w, std::memory_order_relaxed);
        IMG_LOG("screen width = %d", w);
    }
    return w;
}

void chatImageSender::computeGeom(int w, int h, int& outW, int& outH) const {
    if (outW < 1) outW = 1;
    if (outW > 512) outW = 512;
    outH = (int)((float)h * outW / ((float)w * aspectMul));
    if (outH < 1) outH = 1;
    if (outH > 4096) outH = 4096;
    if (maxRows > 0 && outH > maxRows) {
        outW = std::max(1, (int)(((int64_t)outW * maxRows) / outH));
        outH = (int)((float)h * outW / ((float)w * aspectMul));
        if (outH < 1) outH = 1;
        if (outH > maxRows) outH = maxRows;
    }
}

std::string chatImageSender::wrapWithSizeTag(const std::string& s) const {
    if (sizeTag > 0 && !s.empty())
        return "<size=" + std::to_string(sizeTag) + ">" + s + "</size>";
    return s;
}

void chatImageSender::refreshSrcDim(const std::string& path) {
    if (path == cachedSrcPath) return;
    cachedSrcPath = path;
    cachedSrcW = cachedSrcH = 0;
    int c = 0;
    if (!stbi_info(path.c_str(), &cachedSrcW, &cachedSrcH, &c))
        cachedSrcW = cachedSrcH = 0;
}

// =====================================================================
// Рендер
// =====================================================================
std::string chatImageSender::renderColorBlocks(const uint8_t* rgba, int w, int h, int outW, int outH) {
    if (outW < 1) outW = 1;
    if (outH < 1) outH = 1;
    const SrgbTables& tb = srgb();

    std::vector<uint32_t> cellBuf((size_t)outW * outH);
    for (int oy = 0; oy < outH; ++oy) {
        for (int ox = 0; ox < outW; ++ox) {
            int sx0 = ox * w / outW, sx1 = (ox + 1) * w / outW;
            int sy0 = oy * h / outH, sy1 = (oy + 1) * h / outH;
            if (sx1 <= sx0) sx1 = sx0 + 1;
            if (sy1 <= sy0) sy1 = sy0 + 1;

            float lr = 0, lg = 0, lb = 0; uint32_t cnt = 0;
            for (int y = sy0; y < sy1; ++y) {
                for (int x = sx0; x < sx1; ++x) {
                    const uint8_t* p = rgba + ((size_t)y * w + x) * 4;
                    ++cnt;
                    if (p[3] < 128) continue;
                    lr += tb.toLin[p[0]];
                    lg += tb.toLin[p[1]];
                    lb += tb.toLin[p[2]];
                }
            }
            if (!cnt) cnt = 1;
            uint32_t rv = tb.toSrgb[std::min(4095, (int)(lr / cnt * 4095.0f))];
            uint32_t gv = tb.toSrgb[std::min(4095, (int)(lg / cnt * 4095.0f))];
            uint32_t bv = tb.toSrgb[std::min(4095, (int)(lb / cnt * 4095.0f))];
            cellBuf[(size_t)oy * outW + ox] = (rv << 16) | (gv << 8) | bv;
        }
    }

    std::string out;
    char tag[32];

    if (renderMode == DIRECT_HEX) {
        out.reserve((size_t)outW * outH * 26);
        uint32_t curCol = 0xFFFFFFFF;
        bool     colOpen = false;
        for (int oy = 0; oy < outH; ++oy) {
            int ox = 0;
            while (ox < outW) {
                uint32_t c = cellBuf[(size_t)oy * outW + ox];
                int end = ox + 1;
                while (end < outW && cellBuf[(size_t)oy * outW + end] == c) ++end;
                if (!colOpen || c != curCol) {
                    if (colOpen) out += "</color>";
                    snprintf(tag, sizeof(tag), "<color=#%06X>", c & 0xFFFFFF);
                    out += tag;
                    curCol  = c;
                    colOpen = true;
                }
                for (int i = ox; i < end; ++i) out += "\xE2\x96\x88";
                ox = end;
            }
            if (oy + 1 < outH) out += '\n';
        }
        if (colOpen) out += "</color>";
        return out;
    }

    int psz = paletteSize < 2 ? 2 : (paletteSize > 256 ? 256 : paletteSize);
    int uniq = countUnique(cellBuf);
    if (psz > uniq) psz = uniq;

    std::vector<PalColor> pal = buildPalette(cellBuf, psz);
    if (pal.empty()) return {};

    std::vector<std::string> palTag(pal.size());
    for (size_t i = 0; i < pal.size(); ++i) {
        snprintf(tag, sizeof(tag), "<color=#%02X%02X%02X>",
                 pal[i].r, pal[i].g, pal[i].b);
        palTag[i] = tag;
    }

    std::vector<std::pair<uint32_t, uint8_t>> mapCache;
    mapCache.reserve(256);
    auto mapColor = [&](uint32_t c) -> uint8_t {
        for (auto& p : mapCache) if (p.first == c) return p.second;
        uint8_t idx = (uint8_t)nearestPal(pal,
            (c >> 16) & 0xFF, (c >> 8) & 0xFF, c & 0xFF);
        if (mapCache.size() < 4096) mapCache.push_back({c, idx});
        return idx;
    };

    bool useDither = dither && ditherAmp > 0;
    std::vector<uint8_t> idxBuf(cellBuf.size());
    if (useDither) {
        for (size_t i = 0; i < cellBuf.size(); ++i) {
            uint32_t c = cellBuf[i];
            float t   = ((float)kBayer4[((i / (size_t)outW) & 3) * 4 + ((i % (size_t)outW) & 3)]
                        + 0.5f) / 16.0f - 0.5f;
            float off = t * (float)ditherAmp;
            int r = std::clamp((int)((c >> 16) & 0xFF) + (int)off, 0, 255);
            int g = std::clamp((int)((c >>  8) & 0xFF) + (int)off, 0, 255);
            int b = std::clamp((int)( c        & 0xFF) + (int)off, 0, 255);
            idxBuf[i] = (uint8_t)nearestPal(pal, r, g, b);
        }
    } else {
        for (size_t i = 0; i < cellBuf.size(); ++i)
            idxBuf[i] = mapColor(cellBuf[i]);
    }

    out.reserve((size_t)outW * outH * 26);
    int curIdx = -1;
    for (int oy = 0; oy < outH; ++oy) {
        int ox = 0;
        while (ox < outW) {
            int idx = idxBuf[(size_t)oy * outW + ox];
            int end = ox + 1;
            while (end < outW && idxBuf[(size_t)oy * outW + end] == idx) ++end;
            if (idx != curIdx) {
                if (curIdx >= 0) out += "</color>";
                out += palTag[idx];
                curIdx = idx;
            }
            for (int i = ox; i < end; ++i) out += "\xE2\x96\x88";
            ox = end;
        }
        if (oy + 1 < outH) out += '\n';
    }
    if (curIdx >= 0) out += "</color>";
    return out;
}

std::string chatImageSender::renderGrayscaleAscii(const uint8_t* rgba, int w, int h, int outW, int outH) {
    if (outW < 1) outW = 1;
    if (outH < 1) outH = 1;

    const char* ramp = invert ? "@%#*+=-:. " : " .:-=+*#%@";
    int rampLen = (int)strlen(ramp);

    std::string out;
    out.reserve((size_t)outW * outH + outH);
    for (int oy = 0; oy < outH; ++oy) {
        for (int ox = 0; ox < outW; ++ox) {
            int sx0 = ox * w / outW, sx1 = (ox + 1) * w / outW;
            int sy0 = oy * h / outH, sy1 = (oy + 1) * h / outH;
            if (sx1 <= sx0) sx1 = sx0 + 1;
            if (sy1 <= sy0) sy1 = sy0 + 1;

            uint64_t lum = 0; uint32_t cnt = 0;
            for (int y = sy0; y < sy1; ++y) {
                for (int x = sx0; x < sx1; ++x) {
                    const uint8_t* p = rgba + ((size_t)y * w + x) * 4;
                    if (p[3] >= 128) lum += (uint64_t)(p[0]*30 + p[1]*59 + p[2]*11) / 100;
                    ++cnt;
                }
            }
            if (!cnt) cnt = 1;
            int l = (int)(lum / cnt);
            int idx = l * (rampLen - 1) / 255;
            if (idx < 0) idx = 0;
            if (idx >= rampLen) idx = rampLen - 1;
            out += ramp[idx];
        }
        if (oy + 1 < outH) out += '\n';
    }
    return out;
}

std::string chatImageSender::renderImage(const std::string& path) {
    int sw = wrapGuard ? queryScreenWidth() : 0;
    char key[900];
    snprintf(key, sizeof(key), "%s|%d|%d|%.3f|%d|%d|%d|f%d|%02X%02X%02X|dt%d|%d|g%.2f|wg%d|%d",
             path.c_str(), precisionW, renderMode, aspectMul,
             (int)invert, paletteSize, sizeTag,
             (int)flattenAlpha,
             (int)(bgCol[0] * 255.0f), (int)(bgCol[1] * 255.0f), (int)(bgCol[2] * 255.0f),
             (dither && renderMode == PALETTE_MEDIAN) ? ditherAmp : 0,
             maxRows, chatFrac, (int)wrapGuard, sw);
    if (lastKey == key && !lastText.empty()) return lastText;

    int w = 0, h = 0, ch = 0;
    unsigned char* data = stbi_load(path.c_str(), &w, &h, &ch, 4);
    if (!data) { IMG_ERR("stbi_load failed: %s", path.c_str()); return {}; }

    if (flattenAlpha && ch == 4)
        flattenAlphaInPlace(data, (size_t)w * h);

    int outW = precisionW;
    if (wrapGuard && sizeTag > 0 && sw > 0) {
        int capW = (int)((float)sw * chatFrac / (float)sizeTag);
        if (capW < 8)   capW = 8;
        if (capW > 512) capW = 512;
        if (outW > capW) {
            IMG_LOG("wrap-guard: width %d -> %d (screen %d, chatFrac %.2f, size %d)",
                    outW, capW, sw, chatFrac, sizeTag);
            outW = capW;
        }
    }
    int outH = 0;
    computeGeom(w, h, outW, outH);

    std::string out = (renderMode == GRAYSCALE_ASCII)
        ? renderGrayscaleAscii(data, w, h, outW, outH)
        : renderColorBlocks (data, w, h, outW, outH);

    stbi_image_free(data);
    out = wrapWithSizeTag(out);

    lastKey  = key;
    lastText = out;
    IMG_LOG("rendered '%s' -> %zu chars (%dx%d src, sizeTag=%d)",
            path.c_str(), out.size(), w, h, sizeTag);
    return out;
}

// =====================================================================
// Auto-tune
// =====================================================================
void chatImageSender::buildAutoLevels() {
    autoLevels.clear();

    int szT = maxSizeTag;
    if (szT < 1) szT = 1;
    if (szT > 7) szT = 7;   // жёсткий лимит: размер шрифта не выше 7

    int baseW = 30 + (sharpPref * 90) / 100;   // 30..120

    int mode, pal;
    if (colorPref >= 67) {
        mode = DIRECT_HEX;
        pal  = 64;
    } else if (colorPref >= 34) {
        mode = PALETTE_MEDIAN;
        pal  = 16 + ((colorPref - 34) * 240) / 33;
    } else {
        mode = GRAYSCALE_ASCII;
        pal  = 0;
    }

    const int baseChars = 16000;

    autoLevels.push_back({szT, baseW,             pal,      mode, baseChars});
    autoLevels.push_back({szT, baseW * 75 / 100,  pal,      mode, baseChars});
    autoLevels.push_back({szT, baseW * 55 / 100,  pal,      mode, baseChars});
    autoLevels.push_back({szT, baseW * 55 / 100,  pal,      mode, baseChars / 2});

    if (mode == DIRECT_HEX) {
        autoLevels.push_back({szT, baseW * 55 / 100, 128, PALETTE_MEDIAN, baseChars / 2});
        autoLevels.push_back({szT, baseW * 45 / 100,  64, PALETTE_MEDIAN, baseChars / 2});
        autoLevels.push_back({szT, baseW * 35 / 100,  32, PALETTE_MEDIAN, baseChars / 4});
        autoLevels.push_back({szT, baseW * 30 / 100,  16, PALETTE_MEDIAN, baseChars / 4});
    } else if (mode == PALETTE_MEDIAN) {
        autoLevels.push_back({szT, baseW * 45 / 100, pal / 2, PALETTE_MEDIAN, baseChars / 2});
        autoLevels.push_back({szT, baseW * 35 / 100, pal / 4, PALETTE_MEDIAN, baseChars / 4});
        autoLevels.push_back({szT, baseW * 30 / 100, 16,      PALETTE_MEDIAN, baseChars / 4});
    } else {
        autoLevels.push_back({szT, baseW * 45 / 100, 0, GRAYSCALE_ASCII, baseChars / 2});
    }
    autoLevels.push_back({szT, baseW * 35 / 100, 0, GRAYSCALE_ASCII, baseChars / 4});
    autoLevels.push_back({szT, 20,               0, GRAYSCALE_ASCII, baseChars / 8});
    autoLevels.push_back({szT, 10,               0, GRAYSCALE_ASCII, 2000});

    for (auto& L : autoLevels) {
        if (L.precisionW < 8)    L.precisionW = 8;
        if (L.precisionW > 256)  L.precisionW = 256;
        if (L.maxChars   < 1000) L.maxChars   = 1000;
    }
}

void chatImageSender::applyAutoLevel(int level) {
    if (level < 0 || level >= (int)autoLevels.size()) return;
    const AutoLevel& L = autoLevels[level];
    sizeTag     = L.sizeTag;
    precisionW  = L.precisionW;
    paletteSize = L.paletteSize;
    renderMode  = L.renderMode;
    maxChars    = L.maxChars;
}

void chatImageSender::startAutoSend(const std::string& path) {
    if (!initApi()) {
        NotificationManager::get().add("ChatImage: API not ready");
        return;
    }

    if (colorPref != lastColorPref ||
        sharpPref != lastSharpPref ||
        maxSizeTag != lastMaxSizeTag) {
        lastWorkingLevel = -1;
        lastColorPref    = colorPref;
        lastSharpPref    = sharpPref;
        lastMaxSizeTag   = maxSizeTag;
    }

    buildAutoLevels();
    if (autoLevels.empty()) {
        NotificationManager::get().add("ChatImage: no quality levels");
        return;
    }

    int startLevel = (lastWorkingLevel >= 0) ? lastWorkingLevel : 0;
    if (startLevel >= (int)autoLevels.size())
        startLevel = (int)autoLevels.size() - 1;

    currentAutoLevel = startLevel;
    applyAutoLevel(startLevel);
    pendingImgPath = path;

    std::string txt = renderImage(path);
    if (txt.empty()) {
        currentAutoLevel = -1;
        pendingImgPath.clear();
        NotificationManager::get().add("ChatImage: render failed");
        return;
    }

    std::lock_guard lk(pendingMx);
    ++pendingGen;
    pendingQueue.clear();
    pendingQueueIdx = 0;

    if ((int)txt.size() <= maxChars) {
        pendingQueue.push_back(std::move(txt));
    } else {
        pendingQueue = splitMessage(txt, maxChars);
    }
    if (pendingQueue.empty()) {
        pendingSend = false;
        currentAutoLevel = -1;
        pendingImgPath.clear();
        NotificationManager::get().add("ChatImage: cannot split");
        return;
    }

    pendingSend    = true;
    lastSendTickMs = 0;
    IMG_LOG("auto-send: start level %d/%zu, %zu chunks, W=%d, mode=%d, budget=%d",
            startLevel, autoLevels.size(), pendingQueue.size(),
            precisionW, renderMode, maxChars);

    if (!isEnabled()) setEnabled(true);
}

void chatImageSender::sendImageSmart(const std::string& path) {
    if (autoQuality && !debugMode) {
        startAutoSend(path);
    } else {
        std::string txt = renderImage(path);
        enqueueSend(txt);
    }
}

// =====================================================================
// Lifecycle
// =====================================================================
void chatImageSender::initFiles() {
    imgBrowser.SetEmbedMode(true, ImVec2(0, 280));
    imgBrowser.SetRootDir(imagesDir);
    imgBrowser.SetExtensions({".png", ".jpg", ".jpeg", ".bmp", ".tga"});
}

void chatImageSender::onEnable() {
    if (!initApi()) IMG_ERR("initApi failed on enable");
    initFiles();
    IMG_LOG("enabled (apiReady=%d)", (int)apiReady);
}

void chatImageSender::onDisable() {
    cancelQueue();
}

void chatImageSender::cancelQueue() {
    std::lock_guard lk(pendingMx);
    pendingSend = false;
    pendingQueue.clear();
    pendingQueueIdx = 0;
    ++pendingGen;
    currentAutoLevel = -1;
    pendingImgPath.clear();
}

void chatImageSender::onTick() {
    uint64_t    myGen = 0;
    std::string chunk;
    {
        std::lock_guard lk(pendingMx);
        if (!pendingSend) return;
        if (pendingQueueIdx >= pendingQueue.size()) {
            pendingSend = false;
            pendingQueue.clear();
            pendingQueueIdx = 0;
            return;
        }
        uint64_t now = nowMs();
        if (lastSendTickMs != 0 && now - lastSendTickMs < (uint64_t)sendCooldownMs)
            return;
        lastSendTickMs = now;
        myGen = pendingGen;
        chunk = pendingQueue[pendingQueueIdx];
    }

    bool ok = sendMessage(chunk);

    if (ok) {
        std::lock_guard lk(pendingMx);
        if (pendingGen != myGen || !pendingSend) return;

        lastSentOk   = true;
        lastSentSize = (int)chunk.size();
        ++pendingQueueIdx;

        if (pendingQueueIdx >= pendingQueue.size()) {
            pendingSend = false;
            pendingQueue.clear();
            pendingQueueIdx = 0;

            if (autoQuality && currentAutoLevel >= 0) {
                lastWorkingLevel = currentAutoLevel;
                if (currentAutoLevel > 0) {
                    NotificationManager::get().add(
                        "ChatImage: sent at quality level " +
                        std::to_string(currentAutoLevel + 1) + "/" +
                        std::to_string(autoLevels.size()));
                }
                currentAutoLevel = -1;
                pendingImgPath.clear();
            }
            IMG_LOG("queue done");
        } else {
            IMG_LOG("chunk %zu/%zu sent (%zu chars)",
                    pendingQueueIdx, pendingQueue.size(), chunk.size());
        }
        return;
    }

    // ---- провал: пробуем понизить качество ----
    bool        doRetry  = false;
    uint64_t    retryGen = 0;
    std::string retryPath;
    {
        std::lock_guard lk(pendingMx);
        if (pendingGen != myGen || !pendingSend) return;

        const bool canRetry =
            autoQuality && currentAutoLevel >= 0 &&
            !pendingImgPath.empty() &&
            currentAutoLevel + 1 < (int)autoLevels.size();

        if (canRetry) {
            ++currentAutoLevel;
            applyAutoLevel(currentAutoLevel);
            retryPath = pendingImgPath;
            retryGen  = pendingGen;
            doRetry   = true;
            IMG_LOG("chunk failed; auto-degrade -> level %d/%zu (W=%d, mode=%d, budget=%d)",
                    currentAutoLevel, autoLevels.size(),
                    precisionW, renderMode, maxChars);
        } else {
            lastSentOk   = false;
            lastSentSize = 0;
            IMG_ERR("chunk %zu/%zu FAILED - aborting",
                    pendingQueueIdx + 1, pendingQueue.size());
            pendingSend = false;
            pendingQueue.clear();
            pendingQueueIdx = 0;
            if (autoQuality) {
                currentAutoLevel = -1;
                pendingImgPath.clear();
            }
        }
    }

    if (!doRetry) return;

    std::string txt = renderImage(retryPath);

    std::lock_guard lk(pendingMx);
    if (pendingGen != retryGen || !pendingSend || !autoQuality) return;

    if (txt.empty()) {
        lastSentOk   = false;
        lastSentSize = 0;
        pendingSend  = false;
        pendingQueue.clear();
        pendingQueueIdx = 0;
        currentAutoLevel = -1;
        pendingImgPath.clear();
        return;
    }

    if ((int)txt.size() <= maxChars) {
        pendingQueue.clear();
        pendingQueue.push_back(std::move(txt));
    } else {
        pendingQueue = splitMessage(txt, maxChars);
    }
    pendingQueueIdx = 0;
    lastSendTickMs  = 0;
}

void chatImageSender::enqueueSend(const std::string& txt) {
    if (txt.empty()) {
        NotificationManager::get().add("ChatImage: empty render");
        return;
    }

    std::lock_guard lk(pendingMx);
    ++pendingGen;
    pendingQueue.clear();
    pendingQueueIdx = 0;
    currentAutoLevel = -1;
    pendingImgPath.clear();

    if ((int)txt.size() <= maxChars) {
        pendingQueue.push_back(txt);
    } else {
        pendingQueue = splitMessage(txt, maxChars);
        if (pendingQueue.empty()) {
            pendingSend = false;
            NotificationManager::get().add("ChatImage: cannot split message");
            return;
        }
        IMG_LOG("split %zu chars -> %zu chunks (budget %d)",
                txt.size(), pendingQueue.size(), maxChars);
    }
    pendingSend    = true;
    lastSendTickMs = 0;

    if (!isEnabled()) setEnabled(true);
}

// =====================================================================
// UI
// =====================================================================
void chatImageSender::onRender() {
    if (!selectedImg.empty()) {
        size_t sl = selectedImg.find_last_of('/');
        ImGui::TextWrapped("Selected: %s",
            (sl != std::string::npos) ? selectedImg.c_str() + sl + 1
                                      : selectedImg.c_str());
    } else {
        ImGui::TextDisabled("(изображение не выбрано)");
    }

    if (ImGui::Button("Open picker...")) imgBrowser.Open();
    ImGui::SameLine();
    if (ImGui::Button("Send Selected") && !selectedImg.empty()) {
        sendImageSmart(selectedImg);
    }
    ImGui::SameLine();
    if (ImGui::Button("Preview split") && !selectedImg.empty()) {
        std::string txt = renderImage(selectedImg);
        if ((int)txt.size() <= maxChars) {
            NotificationManager::get().add(
                "ChatImage: " + std::to_string(txt.size()) +
                " chars = 1 chunk");
        } else {
            auto chunks = splitMessage(txt, maxChars);
            size_t maxLen = 0, total = 0;
            for (auto& c : chunks) { maxLen = std::max(maxLen, c.size()); total += c.size(); }
            NotificationManager::get().add(
                "ChatImage: " + std::to_string(txt.size()) + " chars -> " +
                std::to_string(chunks.size()) + " chunks, max " +
                std::to_string(maxLen) + " chars, total " + std::to_string(total));
        }
    }
    ImGui::SameLine();
    if (ImGui::Button("Cancel queue")) cancelQueue();

    // ---- статус очереди ----
    {
        std::lock_guard lk(pendingMx);
        if (pendingSend) {
            ImGui::TextColored(ImVec4(1.0f, 0.8f, 0.3f, 1.0f),
                               "queue: %zu / %zu",
                               pendingQueueIdx, pendingQueue.size());
        }
    }

    // ---- статус авто-подбора ----
    if (autoQuality && !debugMode) {
        if (currentAutoLevel >= 0 && currentAutoLevel < (int)autoLevels.size()) {
            const AutoLevel& L = autoLevels[currentAutoLevel];
            ImGui::TextColored(ImVec4(1.0f, 0.8f, 0.3f, 1.0f),
                "auto-tune: level %d/%zu  (W=%d, mode=%d, budget=%d)",
                currentAutoLevel + 1, autoLevels.size(),
                L.precisionW, L.renderMode, L.maxChars);
        }
        if (lastWorkingLevel >= 0) {
            ImGui::TextColored(ImVec4(0.6f, 1.0f, 0.6f, 1.0f),
                "last working level: %d/%zu",
                lastWorkingLevel + 1, autoLevels.size());
            ImGui::SameLine();
            if (ImGui::SmallButton("Reset tuning")) {
                lastWorkingLevel = -1;
                lastColorPref = lastSharpPref = lastMaxSizeTag = -1;
            }
        }
    }

    int ssz = lastSentSize.load();
    bool sok = lastSentOk.load();
    if (ssz > 0) {
        if (sok)
            ImGui::TextColored(ImVec4(0.6f, 1.0f, 0.6f, 1.0f),
                               "last sent: %d chars", ssz);
        else
            ImGui::TextColored(ImVec4(1.0f, 0.4f, 0.4f, 1.0f),
                               "last send FAILED (%d chars)", ssz);
    }

    // ---- качество картинки ----
    ImGui::Checkbox("Flatten transparency (fix holes on transparent PNG)", &flattenAlpha);
    if (flattenAlpha) {
        ImGui::SameLine();
        ImGui::ColorEdit3("Rendering background", bgCol, ImGuiColorEditFlags_NoInputs);
    }

    ImGui::Separator();

    // ================================================================
    // ПРЕДПОЧТЕНИЯ игрока
    // ================================================================
    ImGui::Checkbox("Auto quality (try best, degrade on fail)", &autoQuality);
    if (autoQuality && !debugMode) {
        ImGui::SliderInt("Color detail", &colorPref, 0, 100,
                         colorPref >= 67 ? "full hex" :
                         (colorPref >= 34 ? "palette" : "grayscale"));
        ImGui::SliderInt("Sharpness", &sharpPref, 0, 100,
                         "(%d%% quality vs size)");
        ImGui::SliderInt("Max font size", &maxSizeTag, 1, 7, "size=%d (limit 7)");
        if (maxSizeTag > 7) maxSizeTag = 7;
        if (maxSizeTag < 1) maxSizeTag = 1;

        if (!selectedImg.empty()) {
            refreshSrcDim(selectedImg);
            if (cachedSrcW > 0 && cachedSrcH > 0) {
                int outW2 = precisionW, outH2 = 0;
                computeGeom(cachedSrcW, cachedSrcH, outW2, outH2);
                int cells = outW2 * outH2;
                int bpc   = maxChars / std::max(1, cells);

                ImVec4 col = (bpc >= 22) ? ImVec4(0.6f, 1.0f, 0.6f, 1.0f)
                           : (bpc >= 14) ? ImVec4(1.0f, 1.0f, 0.5f, 1.0f)
                           :               ImVec4(1.0f, 0.4f, 0.4f, 1.0f);
                ImGui::TextColored(col,
                    "src %dx%d  →  %dx%d = %d cells  |  %d B/cell",
                    cachedSrcW, cachedSrcH, outW2, outH2, cells, bpc);
            }
        }
    }

    // ================================================================
    // DEBUG: микрокрутилки
    // ================================================================
    if (ImGui::CollapsingHeader("Debug (micro-settings)")) {
        ImGui::Checkbox("Debug mode — use manual settings directly", &debugMode);

        const char* modes[] = { "Direct Hex (RLE)", "Palette (median cut)", "Grayscale ASCII" };
        ImGui::Combo("Mode", &renderMode, modes, 3);
        ImGui::SliderInt  ("Width (chars)", &precisionW, 8, 256);
        ImGui::InputInt   ("Size tag (0=off)", &sizeTag);
        if (sizeTag < 0)   sizeTag = 0;
        if (sizeTag > 500) sizeTag = 500;
        if (sizeTag > 0) {
            int estWrap = 370 / sizeTag;
            ImGui::TextDisabled("size=%d  →  wrap ≈ %d  →  cells ≈ %d (square)",
                                sizeTag, estWrap, estWrap * estWrap);
        }
        ImGui::SliderFloat("Aspect (H/W)", &aspectMul, 0.5f, 3.0f, "%.2f");

        ImGui::Checkbox("Wrap guard (fit chat width)", &wrapGuard);
        if (wrapGuard) {
            ImGui::SliderFloat("Chat width (screen frac)", &chatFrac, 0.15f, 1.0f, "%.2f");
            int sw = queryScreenWidth();
            if (sw > 0 && sizeTag > 0) {
                int capW = (int)((float)sw * chatFrac / (float)sizeTag);
                ImGui::TextDisabled("screen %d px  ->  max row ~%d chars at size=%d",
                                    sw, std::max(0, capW), sizeTag);
            } else {
                ImGui::TextDisabled("screen size unavailable (guard inactive)");
            }
        }
        ImGui::Checkbox("Dither (palette mode)", &dither);
        if (dither)
            ImGui::SliderInt("Dither amplitude", &ditherAmp, 0, 128);
        ImGui::SliderInt("Max rows (0 = unlimited)", &maxRows, 0, 512);

        if (renderMode == PALETTE_MEDIAN)
            ImGui::SliderInt("Palette", &paletteSize, 4, 256, "%d colors",
                             ImGuiSliderFlags_Logarithmic);
        if (renderMode == GRAYSCALE_ASCII)
            ImGui::Checkbox("Invert ramp", &invert);

        ImGui::InputInt("Max chars / chunk budget", &maxChars);
        if (maxChars < 100)    maxChars = 100;
        if (maxChars > 160000) maxChars = 160000;

        ImGui::SliderInt("Send cooldown (ms)", &sendCooldownMs, 0, 1000);
        ImGui::Checkbox("Send as system", &sendAsSystem);

        if (!selectedImg.empty()) {
            refreshSrcDim(selectedImg);
            if (cachedSrcW > 0 && cachedSrcH > 0) {
                int outW2 = precisionW, outH2 = 0;
                computeGeom(cachedSrcW, cachedSrcH, outW2, outH2);
                int cells = outW2 * outH2;
                int bpc   = maxChars / std::max(1, cells);

                ImVec4 col = (bpc >= 22) ? ImVec4(0.6f, 1.0f, 0.6f, 1.0f)
                           : (bpc >= 14) ? ImVec4(1.0f, 1.0f, 0.5f, 1.0f)
                           :               ImVec4(1.0f, 0.4f, 0.4f, 1.0f);
                ImGui::TextColored(col,
                    "src %dx%d  →  %dx%d = %d cells  |  %d B/cell  (hex needs ~27/RLE)",
                    cachedSrcW, cachedSrcH, outW2, outH2, cells, bpc);
            }
        }
    }

    // ---- калибровка ----
    ImGui::Separator();
    ImGui::TextDisabled("Calibration (send to chat, then observe):");
    if (ImGui::Button("Aspect test (8×8 █ square)")) {
        std::string t;
        for (int y = 0; y < 8; ++y) {
            for (int x = 0; x < 8; ++x) t += "\xE2\x96\x88";
            if (y < 7) t += '\n';
        }
        enqueueSend(wrapWithSizeTag(t));
    }
    ImGui::SameLine();
    if (ImGui::Button("Wrap test (200×█ row)")) {
        std::string t;
        for (int i = 0; i < 200; ++i) t += "\xE2\x96\x88";
        enqueueSend(wrapWithSizeTag(t));
    }
    ImGui::SameLine();
    ImGui::TextDisabled("(aspect: квадрат = OK; wrap: посчитай █ в строке)");

    ImGui::Separator();

    // ---- выбор файла: встроенный браузер (child-область с обводкой) ----
    if (imgBrowser.IsOpen()) imgBrowser.Display();
    if (imgBrowser.HasSelected()) {
        auto picked = imgBrowser.GetSelected();
        if (!picked.empty()) {
            selectedImg = picked[0];
            cachedSrcPath.clear();
            IMG_LOG("picked: %s", selectedImg.c_str());
        }
        imgBrowser.ClearSelected();
    }

    ImGui::Separator();
    ImGui::Text("API: %s", apiReady ? "ready" : "not init");
}

REGISTER_MODULE(chatImageSender);
