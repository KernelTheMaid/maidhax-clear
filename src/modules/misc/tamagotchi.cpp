#include "modules/misc/tamagotchi.hpp"
#include "ui/notifications/notification_manager.hpp"
#include "Includes/log.h"
#include "game/gameFuncs.hpp"

#include <imgui.h>
#include <nlohmann/json.hpp>

#include <algorithm>
#include <cctype>
#include <chrono>
#include <cmath>
#include <cstring>
#include <map>
#include <dirent.h>
#include <fstream>
#include <random>
#include <sys/stat.h>

static uint64_t tamNowMs() {
    using namespace std::chrono;
    return (uint64_t)duration_cast<milliseconds>(
        steady_clock::now().time_since_epoch()).count();
}

static std::string tamLower(std::string s) {
    std::transform(s.begin(), s.end(), s.begin(),
                   [](unsigned char c){ return (char)std::tolower(c); });
    return s;
}

static bool tamHasExt(const std::string& name, const char* ext) {
    size_t el = strlen(ext);
    return name.size() >= el &&
           tamLower(name.substr(name.size() - el)) == ext;
}

bool tamagotchi::onServer() {
    if (!PlayerList) return false;
    return !ArrayToVector(PlayerList()).empty();
}

std::string tamagotchi::chatLine(const std::string& text) {
    char hex[8];
    snprintf(hex, sizeof(hex), "#%02X%02X%02X",
             (int)(chatColor_[0] * 255.0f + 0.5f),
             (int)(chatColor_[1] * 255.0f + 0.5f),
             (int)(chatColor_[2] * 255.0f + 0.5f));
    std::string name = "Tamagotchi";
    {
        std::lock_guard lk(setMx_);
        if (loadedSet_ && !loadedSet_->displayName.empty())
            name = loadedSet_->displayName;
    }
    return "<color=" + std::string(hex) + ">" + name + ":</color>" + text;
}

static bool readFileBytes(const std::string& path,
                          std::vector<unsigned char>& out) {
    std::ifstream f(path, std::ios::binary);
    if (!f) return false;
    f.seekg(0, std::ios::end);
    std::streamoff n = f.tellg();
    if (n <= 0) return false;
    out.resize((size_t)n);
    f.seekg(0, std::ios::beg);
    f.read(reinterpret_cast<char*>(out.data()), n);
    return (bool)f;
}

// =====================================================================
// Загрузка тамагочи (worker thread)
// =====================================================================

// info.json (все поля опциональны):
// {
//   "name": "Barsik",
//   "height": 96,            // высота спрайта на экране, px
//   "walkSpeed": 140,        // px/сек
//   "fps": 6,                // fps по умолчанию для всех анимаций
//   "offsetY": 0,            // смещение от низа экрана
//   "static": false,         // не двигается вообще
//   "chatColor": "#57D957",  // цвет имени в чате
//   "anims": { "idle": {"fps": 4}, "walk": {"fps": 10} },
//   "messages": ["мяу", "погладь меня"],
//   "needs": [
//     {"name": "hunger", "value": 80, "decay": 0.5, "crit": 30,
//      "phrases": ["жрать хочу", "накорми меня"]}
//   ]
// }
// Кадры лежат рядом в doom-like формате: idle1.png idle2.png, walk1.png ...
bool tamagotchi::parseInfoJson(const std::string& path, LoadedSet& out) {
    std::vector<unsigned char> bytes;
    if (!readFileBytes(path, bytes)) return false;

    auto j = nlohmann::json::parse(
        (const char*)bytes.data(), (const char*)bytes.data() + bytes.size(),
        nullptr, false);
    if (j.is_discarded() || !j.is_object()) return false;

    if (j.contains("name") && j["name"].is_string())
        out.displayName = j["name"].get<std::string>();
    if (j.contains("height") && j["height"].is_number())
        out.height = std::clamp(j["height"].get<float>(), 16.0f, 512.0f);
    if (j.contains("walkSpeed") && j["walkSpeed"].is_number())
        out.walkSpeed = std::clamp(j["walkSpeed"].get<float>(), 10.0f, 2000.0f);
    if (j.contains("offsetY") && j["offsetY"].is_number())
        out.offsetY = std::clamp(j["offsetY"].get<float>(), -512.0f, 512.0f);
    if (j.contains("static") && j["static"].is_boolean())
        out.isStatic = j["static"].get<bool>();
    if (j.contains("chatColor") && j["chatColor"].is_string()) {
        std::string c = j["chatColor"].get<std::string>();
        if (!c.empty() && c[0] == '#') c.erase(0, 1);
        if (c.size() == 6) {
            unsigned long v = strtoul(c.c_str(), nullptr, 16);
            out.chatColor[0] = ((v >> 16) & 0xFF) / 255.0f;
            out.chatColor[1] = ((v >>  8) & 0xFF) / 255.0f;
            out.chatColor[2] = ( v       & 0xFF) / 255.0f;
        }
    }

    float defFps = 6.0f;
    if (j.contains("fps") && j["fps"].is_number())
        defFps = std::clamp(j["fps"].get<float>(), 1.0f, 60.0f);

    std::map<std::string, float> cfg;
    if (j.contains("anims") && j["anims"].is_object()) {
        for (auto it = j["anims"].begin(); it != j["anims"].end(); ++it) {
            if (!it.value().is_object()) continue;
            float fps = defFps;
            if (it.value().contains("fps") && it.value()["fps"].is_number())
                fps = std::clamp(it.value()["fps"].get<float>(), 1.0f, 60.0f);
            cfg[tamLower(it.key())] = fps;
        }
    }

    if (j.contains("messages") && j["messages"].is_array()) {
        for (auto& m : j["messages"])
            if (m.is_string() && !m.get<std::string>().empty())
                out.messages.push_back(m.get<std::string>());
    }

    if (j.contains("needs") && j["needs"].is_array()) {
        for (auto& nj : j["needs"]) {
            if (!nj.is_object()) continue;
            Need n;
            if (nj.contains("name") && nj["name"].is_string())
                n.name = nj["name"].get<std::string>();
            if (n.name.empty()) n.name = "need";
            if (nj.contains("value") && nj["value"].is_number())
                n.value = std::clamp(nj["value"].get<float>(), 0.0f, 100.0f);
            if (nj.contains("decay") && nj["decay"].is_number())
                n.decayPerMin = std::clamp(nj["decay"].get<float>(), 0.0f, 100.0f);
            if (nj.contains("crit") && nj["crit"].is_number())
                n.crit = std::clamp(nj["crit"].get<float>(), 0.0f, 100.0f);
            if (nj.contains("phrases") && nj["phrases"].is_array())
                for (auto& p : nj["phrases"])
                    if (p.is_string() && !p.get<std::string>().empty())
                        n.phrases.push_back(p.get<std::string>());
            out.needs.push_back(std::move(n));
        }
    }

    for (auto& a : out.anims) {
        auto it = cfg.find(tamLower(a.name));
        a.fps = (it != cfg.end()) ? it->second : defFps;
    }
    return true;
}

// Скан папки: <anim><число>.<png/jpg/bmp/tga>
bool tamagotchi::readFrameFiles(const std::string& dir, LoadedSet& out) {
    DIR* d = opendir(dir.c_str());
    if (!d) return false;

    // anim(lower) -> (номер, полный путь)
    std::map<std::string, std::vector<std::pair<int, std::string>>> found;

    struct dirent* de;
    while ((de = readdir(d)) != nullptr) {
        std::string fn = de->d_name;
        if (fn.empty() || fn[0] == '.') continue;

        size_t dot = fn.find_last_of('.');
        if (dot == std::string::npos || dot == 0) continue;
        std::string ext  = tamLower(fn.substr(dot));
        if (ext != ".png" && ext != ".jpg" && ext != ".jpeg" &&
            ext != ".bmp" && ext != ".tga") continue;

        std::string stem = fn.substr(0, dot);
        size_t i = stem.size();
        while (i > 0 && isdigit((unsigned char)stem[i - 1])) --i;
        if (i >= stem.size()) continue;            // нет номера кадра
        std::string anim = stem.substr(0, i);
        if (anim.empty()) continue;
        int num = atoi(stem.c_str() + i);

        found[tamLower(anim)].push_back(
            {num, dir + (dir.back() == '/' ? "" : "/") + fn});
    }
    closedir(d);

    if (found.empty()) return false;

    // Порядок анимаций: idle, walk, остальные по алфавиту
    auto orderKey = [](const std::string& n) {
        if (n == "idle") return 0;
        if (n == "walk" || n == "run") return 1;
        return 2;
    };
    std::vector<std::string> names;
    names.reserve(found.size());
    for (auto& [n, _] : found) names.push_back(n);
    std::sort(names.begin(), names.end(),
              [&](const std::string& a, const std::string& b) {
                  int ka = orderKey(a), kb = orderKey(b);
                  return ka != kb ? ka < kb : a < b;
              });

    for (auto& n : names) {
        auto& v = found[n];
        std::sort(v.begin(), v.end(),
                  [](auto& a, auto& b) { return a.first < b.first; });
        Anim a;
        a.name = n;
        for (auto& [num, path] : v)
            a.frames.push_back({path, {}, {}});
        out.anims.push_back(std::move(a));
    }

    auto findAnim = [&](std::initializer_list<const char*> keys) -> int {
        for (auto k : keys)
            for (size_t i = 0; i < out.anims.size(); ++i)
                if (out.anims[i].name == k) return (int)i;
        return -1;
    };
    out.walkIdx = findAnim({"walk", "run", "move"});
    out.idleIdx = findAnim({"idle", "stand", "sit"});
    if (out.idleIdx < 0) {
        for (size_t i = 0; i < out.anims.size(); ++i)
            if ((int)i != out.walkIdx) { out.idleIdx = (int)i; break; }
    }
    if (out.walkIdx < 0) out.walkIdx = out.idleIdx;
    if (out.idleIdx < 0) out.idleIdx = out.walkIdx;
    return out.idleIdx >= 0;
}

void tamagotchi::workerRun(std::string dir) {
    auto fail = [&](const std::string& why) {
        LOGE("[TAM] %s", why.c_str());
        NotificationManager::get().add("Tamagotchi: " + why);
        loadFailed_ = true;
        loading_ = false;
    };

    LoadedSet s;
    s.dir = dir;

    if (!parseInfoJson(dir + (dir.back() == '/' ? "" : "/") + "info.json", s))
        return fail(dir + ": info.json не найден или битый");
    if (s.displayName.empty()) {
        size_t sl = dir.find_last_of('/');
        s.displayName = dir.substr(sl + 1);
    }
    if (!readFrameFiles(dir, s))
        return fail(dir + ": кадры не найдены (idle1.png, walk1.png, ...)");

    for (auto& a : s.anims)
        for (auto& f : a.frames) {
            std::vector<unsigned char> bytes;
            if (!readFileBytes(f.path, bytes) ||
                !tex::decodeFromMemory(bytes.data(), bytes.size(), f.decoded)) {
                char b[256];
                snprintf(b, sizeof(b), "кадр не декодился: %s",
                         f.path.c_str());
                return fail(b);
            }
        }

    const std::string name = s.displayName;
    const size_t animCount = s.anims.size();
    {
        std::lock_guard lk(setMx_);
        readySet_ = std::make_unique<LoadedSet>(std::move(s));
    }
    loading_ = false;
    LOGI("[TAM] loaded %s (%zu anims)", name.c_str(), animCount);
}

void tamagotchi::requestLoad(const std::string& dir) {
    if (dir.empty()) return;
    {
        std::lock_guard lk(loadDirMx_);
        loadDir_ = dir;
    }
    loadRequested_ = true;
}

// =====================================================================
// Чат: LogTextManager.DisplayMessage(6)
// =====================================================================
bool tamagotchi::initChatApi() {
    if (chatApiReady_) return true;

    IL2CPP::Class k = IL2CPP::getClass("Assembly-CSharp", "", "LogTextManager");
    if (!k.valid()) k = IL2CPP::getClass("Assembly-CSharp", "Sandbox3D.Modes", "LogTextManager");
    if (!k.valid()) k = IL2CPP::getClass("Assembly-CSharp", "Sandbox3D",       "LogTextManager");
    if (!k.valid()) { LOGE("[TAM] LogTextManager not found"); return false; }

    lmTypeObj_ = k.getTypeObject();
    if (!lmTypeObj_.valid()) { LOGE("[TAM] type obj null"); return false; }

    if (!k.getMethod("DisplayMessage", 6).valid()) {
        LOGE("[TAM] DisplayMessage(6) not found");
        return false;
    }

    IL2CPP::Class objectClass =
        IL2CPP::getClass("UnityEngine.CoreModule", "UnityEngine", "Object");
    if (!objectClass.valid()) { LOGE("[TAM] UnityEngine.Object missing"); return false; }

    struct C { const char* n; int a; };
    static const C cands[] = {
        {"FindObjectOfType",      2}, {"FindObjectOfType",      1},
        {"FindAnyObjectByType",   2}, {"FindFirstObjectByType", 2},
        {"FindAnyObjectByType",   1}, {"FindFirstObjectByType", 1},
    };
    for (auto& c : cands) {
        auto m = objectClass.getMethod(c.n, c.a);
        if (m.valid()) { findMi_ = m; break; }
    }
    if (!findMi_.valid()) { LOGE("[TAM] no Find*ByType"); return false; }

    chatApiReady_ = true;
    LOGI("[TAM] chat api ready");
    return true;
}

IL2CPP::Object tamagotchi::ensureManager() {
    if (!chatApiReady_ || !lmTypeObj_.valid()) return {};

    return (findArgc_ == 2) ? findMi_(lmTypeObj_, true)
                            : findMi_(lmTypeObj_);
}

bool tamagotchi::sendChat(const std::string& msg, bool forceSystem) {
    if (!initChatApi()) return false;

    // вызов может прийти и с render-потока (контекстное меню) — аттачимся
    if (il2cpp_thread_attach && il2cpp_domain_get) {
        void* domain = il2cpp_domain_get();
        if (domain) il2cpp_thread_attach(domain);
    }

    IL2CPP::Object mgr = ensureManager();
    if (!mgr.valid()) { LOGE("[TAM] LogTextManager not found"); return false; }

    auto display = mgr.getMethod("DisplayMessage", 6);
    if (!display.valid()) { LOGE("[TAM] DisplayMessage(6) invalid"); return false; }

    void* msgStr   = monoStringfy(msg);
    void* tagStr   = monoStringfy(tagBuf_);
    void* startStr = monoStringfy(startTagBuf_);
    void* closeStr = monoStringfy(closeTagBuf_);
    if (!msgStr || !tagStr || !startStr || !closeStr) {
        LOGE("[TAM] monoStringfy failed");
        return false;
    }

    bool localVal = localOnly_;
    bool sysVal   = forceSystem ? true : systemMsg_;
    void* args[6] = { msgStr, tagStr, startStr, closeStr, &localVal, &sysVal };

    void* exc = nullptr;
    il2cpp_runtime_invoke(display.get(), mgr.get(), args, &exc);
    return !exc;
}

// =====================================================================
// AI (game thread)
// =====================================================================
void tamagotchi::chooseNextState() {
    static std::mt19937 rng{(unsigned)tamNowMs()};

    size_t animCount = 0;
    {
        std::lock_guard lk(setMx_);
        if (loadedSet_) animCount = loadedSet_->anims.size();
    }
    if (animCount == 0) { stateTime_ = 1.0f; return; }

    if (staticMode_) {
        // стоит на месте, иногда играет сторонней анимацией
        state_ = ST_IDLE;
        stateTime_ = 2.0f + (float)(rng() % 40) / 10.0f;
        curAnim_ = -1;
        if (animCount > 2 && (rng() % 100) < 25) {
            int pick = (int)(rng() % animCount);
            std::lock_guard lk(setMx_);
            if (loadedSet_ && pick != loadedSet_->idleIdx)
                curAnim_ = pick;
        }
        animTime_ = 0.0f;
        return;
    }

    bool walk = (rng() % 100) < 60;   // 60% идти, 40% стоять
    if (walk) {
        state_ = ST_WALK;
        stateTime_ = 2.0f + (float)(rng() % 40) / 10.0f;      // 2..6 c
        dir_ = (rng() % 2) ? 1.0f : -1.0f;
    } else {
        state_ = ST_IDLE;
        stateTime_ = 1.0f + (float)(rng() % 30) / 10.0f;      // 1..4 c
        // иногда простои разыгрываем сторонней анимацией (eat/sleep/...)
        curAnim_ = -1;
        if (animCount > 2 && (rng() % 100) < 25) {
            int pick = (int)(rng() % animCount);
            std::lock_guard lk(setMx_);
            if (loadedSet_ && pick != loadedSet_->walkIdx &&
                pick != loadedSet_->idleIdx)
                curAnim_ = pick;
        }
    }
    animTime_ = 0.0f;
}

void tamagotchi::onTick() {
    uint64_t now = tamNowMs();
    float dt = 0.016f;
    if (lastTickMs_ != 0) {
        dt = (float)(now - lastTickMs_) / 1000.0f;
        if (dt <= 0.0f || dt > 0.25f) dt = 0.016f;
    }
    lastTickMs_ = now;

    std::lock_guard lk(mx_);

    // Распад потребностей
    for (auto& n : needs_) {
        n.value -= n.decayPerMin * (dt / 60.0f);
        if (n.value < 0.0f) n.value = 0.0f;
    }

    if (stateTime_ > 0.0f) stateTime_ -= dt;
    animTime_ += dt;

    if (stateTime_ <= 0.0f) chooseNextState();

    // Движение вдоль низа экрана
    float dispW = displayW_.load(std::memory_order_relaxed);
    float speed = 0.0f, spriteW = 0.0f;
    {
        std::lock_guard lk(setMx_);
        if (loadedSet_) {
            if (state_ == ST_WALK)
                speed = loadedSet_->walkSpeed * speedUser_;
            spriteW = loadedSet_->height * scaleUser_;
        }
    }
    if (!posInit_ && dispW > 1.0f && spriteW > 0.0f) {
        pos_ = (dispW - spriteW) * 0.5f;   // первый кадр — по центру
        posInit_ = true;
    }

    if (staticMode_) {
        if (dispW > 1.0f && spriteW > 0.0f)
            pos_ = staticX_ * std::max(0.0f, dispW - spriteW);
    } else if (state_ == ST_WALK && speed > 0.0f && dispW > 1.0f && spriteW > 0.0f) {
        pos_ += dir_ * speed * dt;
        float maxX = std::max(0.0f, dispW - spriteW);
        if (pos_ <= 0.0f)              { pos_ = 0.0f;          dir_ =  1.0f; }
        else if (pos_ >= maxX)         { pos_ = maxX;          dir_ = -1.0f; }
    }

    // Кадр анимации
    {
        std::lock_guard lk(setMx_);
        if (loadedSet_) {
            int ai = curAnim_;
            if (state_ == ST_WALK)
                ai = loadedSet_->walkIdx;
            else if (ai < 0)
                ai = loadedSet_->idleIdx;
            if (ai >= 0 && ai < (int)loadedSet_->anims.size()) {
                Anim& a = loadedSet_->anims[ai];
                if (!a.frames.empty()) {
                    int f = (int)(animTime_ * a.fps);
                    curFrame_ = f % (int)a.frames.size();
                    curAnim_  = ai;
                }
            }
        }
    }

    // Вход на сервер — «[Server] connected» (или включение уже на сервере)
    if (announceJoin_) {
        bool nowOn = onServer();
        if (nowOn && !wasOnServer_) {
            std::string nm;
            {
                std::lock_guard lk(setMx_);
                if (loadedSet_) nm = loadedSet_->displayName;
            }
            if (!nm.empty() &&
                sendChat("[Server]:<color=gold>" + nm + "</color> connected", true))
                wasOnServer_ = true;
        }
        if (!nowOn) wasOnServer_ = false;
    }

    // Реплики в чат: 70% — жалоба критичной потребности, иначе обычная болтовня
    if (chatEnabled_ && now >= nextChatAt_) {
        std::string msg;
        {
            std::vector<size_t> crit;
            for (size_t i = 0; i < needs_.size(); ++i)
                if (needs_[i].value < needs_[i].crit && !needs_[i].phrases.empty())
                    crit.push_back(i);
            if (!crit.empty() && (rand() % 100) < 70) {
                const Need& n = needs_[crit[rand() % crit.size()]];
                msg = n.phrases[rand() % n.phrases.size()];
            }
        }
        if (msg.empty()) {
            std::lock_guard lk(setMx_);
            if (loadedSet_ && !loadedSet_->messages.empty())
                msg = loadedSet_->messages[
                    (size_t)(rand() % (int)loadedSet_->messages.size())];
        }
        if (!msg.empty()) sendChat(chatLine(msg));

        int lo = std::min(chatMinSec_, chatMaxSec_);
        int hi = std::max(chatMinSec_, chatMaxSec_);
        nextChatAt_ = now + (uint64_t)(lo + rand() % std::max(1, hi - lo + 1)) * 1000ull;
    }
}

// =====================================================================
// Render (GL thread)
// =====================================================================
void tamagotchi::onDrawList(ImDrawList* dl) {
    ImVec2 ds = ImGui::GetIO().DisplaySize;
    displayW_.store(ds.x, std::memory_order_relaxed);
    displayH_.store(ds.y, std::memory_order_relaxed);

    // Новый запрос на загрузку — поднимаем worker (декод в фоне)
    if (loadRequested_.exchange(false)) {
        std::string dir;
        {
            std::lock_guard lk(loadDirMx_);
            dir = loadDir_;
        }
        if (worker_.joinable()) worker_.join();
        loading_    = true;
        loadFailed_ = false;
        worker_ = std::thread(&tamagotchi::workerRun, this, dir);
    }

    // Готовый сет: освобождаем старые GL-текстуры, заливаем новые
    std::unique_ptr<LoadedSet> incoming;
    {
        std::lock_guard lk(setMx_);
        if (readySet_) incoming = std::move(readySet_);
    }
    if (incoming) {
        std::lock_guard lk(setMx_);
        if (loadedSet_)
            for (auto& a : loadedSet_->anims)
                for (auto& f : a.frames)
                    if (f.tex.id) staleTex_.push_back(f.tex);
        for (auto& a : incoming->anims)
            for (auto& f : a.frames)
                tex::upload(f.decoded, f.tex);
        loadedSet_ = std::move(incoming);
    }
    if (incoming) {
        std::lock_guard lk(mx_);
        needs_       = loadedSet_->needs;
        staticMode_  = loadedSet_->isStatic;
        std::memcpy(chatColor_, loadedSet_->chatColor, sizeof(chatColor_));
        pos_         = 0.0f;       // заново по центру
        posInit_     = false;
        ctxOpen_     = false;
    }
    for (auto& t : staleTex_) tex::release(t);
    staleTex_.clear();

    // Рисуем спрайт
    std::unique_ptr<LoadedSet>& set = loadedSet_;
    float x = 0.0f, y = 0.0f, w = 0.0f, h = 0.0f;
    int   ai = -1, fi = 0;
    bool  flip = false;
    {
        std::lock_guard lk(mx_);
        ai   = curAnim_;
        fi   = curFrame_;
        flip = dir_ < 0.0f;
    }
    {
        std::lock_guard lk(setMx_);
        if (!set || ai < 0 || ai >= (int)set->anims.size()) return;
        Anim& a = set->anims[ai];
        if (fi >= (int)a.frames.size()) return;
        Frame& f = a.frames[fi];
        if (!f.tex.id || !f.decoded.valid()) return;

        h = set->height * scaleUser_;
        w = h * (float)f.decoded.width / (float)f.decoded.height;
        x = pos_;
        y = displayH_.load(std::memory_order_relaxed) - h - set->offsetY;

        ImTextureID tid = (ImTextureID)(uintptr_t)f.tex.id;
        ImVec2 uv0(0.0f, 0.0f), uv1(1.0f, 1.0f);
        if (flip) { uv0.x = 1.0f; uv1.x = 0.0f; }
        dl->AddImage(tid, ImVec2(x, y), ImVec2(x + w, y + h), uv0, uv1);

        // даблтап по спрайту — открыть контекстное меню
        spriteMin_ = ImVec2(x, y);
        spriteMax_ = ImVec2(x + w, y + h);
        if (ImGui::IsMouseHoveringRect(spriteMin_, spriteMax_) &&
            ImGui::IsMouseDoubleClicked(0)) {
            ctxOpen_      = true;
            ctxOpenFrame_ = ImGui::GetFrameCount();
            ctxPos_       = ImGui::GetIO().MousePos;
        }
    }
}

// =====================================================================
// Контекстное меню (даблтап по спрайту)
// =====================================================================
void tamagotchi::onWindow() {
    if (!ctxOpen_) return;

    ImGuiIO& io = ImGui::GetIO();

    // клик мимо любого ImGui-окна — закрыть; в кадре открытия не проверяем,
    // чтобы меню не схлопнулось от второго тапа даблклика
    if (ImGui::GetFrameCount() > ctxOpenFrame_ &&
        ImGui::IsMouseClicked(0) &&
        !ImGui::IsWindowHovered(ImGuiHoveredFlags_AnyWindow)) {
        ctxOpen_ = false;
        return;
    }

    ImVec2 pos = ctxPos_;
    pos.x = std::clamp(pos.x, 4.0f, std::max(4.0f, io.DisplaySize.x - 250.0f));
    pos.y = std::clamp(pos.y, 4.0f, std::max(4.0f, io.DisplaySize.y - 220.0f));
    ImGui::SetNextWindowPos(pos, ImGuiCond_Always);
    ImGui::SetNextWindowSize(ImVec2(240, 0), ImGuiCond_Always);

    ImGuiWindowFlags flags = ImGuiWindowFlags_NoTitleBar |
                             ImGuiWindowFlags_NoCollapse   |
                             ImGuiWindowFlags_NoMove       |
                             ImGuiWindowFlags_AlwaysAutoResize |
                             ImGuiWindowFlags_NoSavedSettings;
    if (!ImGui::Begin("##tam_ctx", nullptr, flags)) { ImGui::End(); return; }

    {
        std::lock_guard lk(setMx_);
        if (loadedSet_ && !loadedSet_->displayName.empty())
            ImGui::Text("%s", loadedSet_->displayName.c_str());
    }
    ImGui::Separator();

    {
        std::lock_guard lk(mx_);
        for (size_t i = 0; i < needs_.size(); ++i) {
            bool low = needs_[i].value < needs_[i].crit;
            ImGui::TextColored(
                low ? ImVec4(1.0f, 0.4f, 0.4f, 1.0f)
                    : ImVec4(0.6f, 1.0f, 0.6f, 1.0f),
                "%s: %.0f%%", needs_[i].name.c_str(), needs_[i].value);
            ImGui::SameLine();
            ImGui::PushID((int)i);
            if (ImGui::SmallButton("Восполнить")) needs_[i].value = 100.0f;
            ImGui::PopID();
        }
        if (needs_.empty()) ImGui::TextDisabled("(нет потребностей)");
    }

    ImGui::Separator();
    if (ImGui::SmallButton("Погладить")) {
        std::string msg;
        {
            std::lock_guard lk(setMx_);
            if (loadedSet_ && !loadedSet_->messages.empty())
                msg = loadedSet_->messages[
                    (size_t)(rand() % (int)loadedSet_->messages.size())];
        }
        if (!msg.empty()) sendChat(chatLine(msg));
        ctxOpen_ = false;
    }
    ImGui::SameLine();
    if (ImGui::SmallButton("Закрыть")) ctxOpen_ = false;

    ImGui::End();
}

// =====================================================================
// Lifecycle + UI
// =====================================================================
void tamagotchi::onEnable() {
    if (!uiInitialized_) {
        uiInitialized_ = true;
        tamBrowser_.SetRootDir(
            "/storage/emulated/0/Android/data/com.catsbit.sandbox3d/files/tamagochi");
        tamBrowser_.SetExtensions({".json"});
        tamBrowser_.SetEmbedMode(true, ImVec2(0, 280));
    }
    initChatApi();
    if (!selectedDir_.empty() && !loadedSet_)
        requestLoad(selectedDir_);
    lastTickMs_   = 0;
    wasOnServer_  = false;
}

void tamagotchi::onDisable() {
    lastTickMs_ = 0;
}

tamagotchi::~tamagotchi() {
    if (worker_.joinable()) worker_.join();
}

void tamagotchi::onRender() {
    // ---- статус ----
    if (loading_)
        ImGui::TextColored(ImVec4(1.0f, 0.8f, 0.3f, 1.0f), "загрузка...");
    else if (loadFailed_)
        ImGui::TextColored(ImVec4(1.0f, 0.4f, 0.4f, 1.0f), "ошибка загрузки");
    else if (selectedDir_.empty())
        ImGui::TextDisabled("тамагочи не выбран");

    {
        std::lock_guard lk(setMx_);
        if (loadedSet_) {
            size_t frames = 0;
            for (auto& a : loadedSet_->anims) frames += a.frames.size();
            ImGui::Text("Тамагочи: %s (%zu аним., %zu кадр.)",
                        loadedSet_->displayName.c_str(),
                        loadedSet_->anims.size(), frames);
        }
    }
    {
        std::lock_guard lk(mx_);
        const char* st = (state_ == ST_WALK) ? "walk" : "idle";
        ImGui::TextDisabled("state: %s, anim %d, frame %d, x %.0f",
                            st, curAnim_, curFrame_, pos_);
    }

    // ---- выбор тамагочи ----
    if (ImGui::Button("Выбрать тамагочи...")) tamBrowser_.Open();
    ImGui::TextDisabled("в папке tamagochi/<имя>/ выбери info.json");

    if (tamBrowser_.IsOpen()) tamBrowser_.Display();
    if (tamBrowser_.HasSelected()) {
        auto picked = tamBrowser_.GetSelected();
        if (!picked.empty()) {
            std::string p = picked[0];
            size_t sl = p.find_last_of('/');
            selectedDir_ = (sl != std::string::npos) ? p.substr(0, sl) : p;
            requestLoad(selectedDir_);
            LOGI("[TAM] picked dir: %s", selectedDir_.c_str());
        }
        tamBrowser_.ClearSelected();
    }

    ImGui::SameLine();
    if (ImGui::Button("Перезагрузить") && !selectedDir_.empty())
        requestLoad(selectedDir_);

    ImGui::Separator();

    // ---- поведение ----
    ImGui::SliderFloat("Размер",  &scaleUser_, 0.25f, 4.0f, "x%.2f");
    ImGui::SliderFloat("Скорость", &speedUser_, 0.1f, 4.0f, "x%.2f");
    {
        std::lock_guard lk(mx_);
        ImGui::Checkbox("Статичный (без ходьбы)", &staticMode_);
        if (staticMode_)
            ImGui::SliderFloat("Позиция X", &staticX_, 0.0f, 1.0f, "%.2f");
    }

    ImGui::Separator();

    // ---- потребности ----
    {
        std::lock_guard lk(mx_);
        ImGui::Text("Потребности (даблтап по питомцу — меню): %zu", needs_.size());
        for (size_t i = 0; i < needs_.size(); ++i) {
            Need& n = needs_[i];
            ImGui::PushID((int)i);
            bool low = n.value < n.crit;
            ImGui::TextColored(
                low ? ImVec4(1.0f, 0.4f, 0.4f, 1.0f)
                    : ImVec4(0.6f, 1.0f, 0.6f, 1.0f),
                "%s: %.0f%%", n.name.c_str(), n.value);
            ImGui::SliderFloat("крит", &n.crit, 0.0f, 100.0f, "crit < %.0f");
            ImGui::SliderFloat("распад/мин", &n.decayPerMin, 0.0f, 20.0f, "%.2f");
            if (ImGui::SmallButton("Восполнить")) n.value = 100.0f;
            ImGui::PopID();
        }
        if (needs_.empty()) ImGui::TextDisabled("(в info.json нет needs)");
    }
    if (ImGui::Button("Сбросить потребности")) {
        std::lock_guard lk(mx_);
        std::lock_guard lk2(setMx_);
        if (loadedSet_) needs_ = loadedSet_->needs;
    }

    ImGui::Separator();

    // ---- чат ----
    ImGui::Checkbox("Реплики в чат", &chatEnabled_);
    if (chatEnabled_) {
        ImGui::SliderInt("Мин. интервал (сек)", &chatMinSec_, 5, 600);
        ImGui::SliderInt("Макс. интервал (сек)", &chatMaxSec_, 5, 600);
        if (chatMinSec_ > chatMaxSec_) std::swap(chatMinSec_, chatMaxSec_);
        ImGui::Checkbox("Только локально (local)", &localOnly_);
        ImGui::SameLine();
        ImGui::Checkbox("Как системное (system)", &systemMsg_);
        ImGui::ColorEdit3("Цвет имени", chatColor_, ImGuiColorEditFlags_NoInputs);
        ImGui::SameLine();
        ImGui::Checkbox("[Server] connected при входе", &announceJoin_);
        if (ImGui::Button("Тестовая реплика")) {
            std::string msg;
            {
                std::lock_guard lk(setMx_);
                if (loadedSet_ && !loadedSet_->messages.empty())
                    msg = loadedSet_->messages.front();
            }
            if (!msg.empty()) sendChat(chatLine(msg));
            else NotificationManager::get().add("Tamagotchi: нет реплик в info.json");
        }
    }

    ImGui::Separator();
    ImGui::Text("API: %s", chatApiReady_ ? "ready" : "not init");
}

REGISTER_MODULE(tamagotchi);
