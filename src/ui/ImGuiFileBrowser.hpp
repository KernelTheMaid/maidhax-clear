#pragma once
// Простой файловый браузер для ImGui (header-only, без внешних зависимостей,
// POSIX dirent/stat - подходит для Android).
//
// Возможности:
//   - отдельное окно в текущей теме ImGui (цвета берутся из ImGuiStyle);
//   - список папок и файлов, переход по клику, выход на уровень выше,
//     домашняя директория и "хлебные крошки" с кликабельными сегментами;
//   - одиночный и мульти-выбор файлов;
//   - режим загрузки (Open) и сохранения (Save, с подтверждением перезаписи);
//   - фильтр расширений, фильтр по подстроке, показ/скрытие dot-файлов;
//   - флаг LockRoot: нельзя подняться выше заданной директории;
//   - создание папки; размеры файлов; сортировка: папки, затем файлы;
//   - флаг Thumbnails: превью картинок (декод в фоновом треде через tex::,
//     GL-загрузка порциями на рендер-треде, кэш на папку, даунскейл);
//   - режим встраивания: не отдельное окно, а child-область в текущем
//     окне/меню с обводкой (SetEmbedMode(true, size)).
//
// Использование:
//   ImGuiFileBrowser fb("Выбрать изображения", ImGuiFileBrowser::SelectMultiple);
//   fb.SetRootDir("/storage/emulated/0/Download");
//   fb.SetExtensions({".png", ".jpg", ".jpeg", ".bmp"});
//   fb.Open();                       // показать окно
//   // в кадровом цикле, пока fb.IsOpen():
//   fb.Display();
//   if (fb.HasSelected()) {
//       auto files = fb.GetSelected();   // полные пути
//       fb.ClearSelected();
//   }
//   // или встроить в существующее меню вместо отдельного окна:
//   fb.SetEmbedMode(true, ImVec2(0, 300));   // child-область с обводкой

#include <imgui.h>

#include "ui/texture_loader.hpp"

#include <algorithm>
#include <cctype>
#include <condition_variable>
#include <cstdint>
#include <cstdio>
#include <deque>
#include <fstream>
#include <iterator>
#include <map>
#include <cmath>
#include <cstring>
#include <mutex>
#include <set>
#include <string>
#include <thread>
#include <vector>

#include <dirent.h>
#include <sys/stat.h>

class ImGuiFileBrowser {
public:
    enum FlagBits {
        None           = 0,
        SaveMode       = 1 << 0,   // сохранение (поле имени + перезапись) вместо загрузки
        SelectMultiple = 1 << 1,   // выбор нескольких файлов
        LockRoot       = 1 << 2,   // не давать подняться выше rootDir
        ShowHidden     = 1 << 3,   // dot-файлы видны сразу
        Thumbnails     = 1 << 4,   // превью картинок (декод в фоне, кэш на папку)
    };

    explicit ImGuiFileBrowser(std::string title, int flags = None)
        : title_(std::move(title)), flags_(flags) {
        showHidden_ = (flags_ & ShowHidden) != 0;
    }

    ~ImGuiFileBrowser() {
        {
            std::lock_guard<std::mutex> lk(thumbMx_);
            stopWorker_ = true;
        }
        thumbCv_.notify_all();
        if (thumbWorker_.joinable()) thumbWorker_.join();
        releaseThumbs();
    }

    ImGuiFileBrowser(const ImGuiFileBrowser&) = delete;
    ImGuiFileBrowser& operator=(const ImGuiFileBrowser&) = delete;

    // ---- настройка ----
    void SetRootDir(const std::string& dir) {
        rootDir_ = cleanPath(dir);
        if (curDir_.empty()) navigate(rootDir_);
    }

    void SetExtensions(const std::vector<std::string>& exts) {
        exts_.clear();
        exts_.reserve(exts.size());
        for (const auto& e : exts) {
            std::string t = toLowerStr(e);
            if (!t.empty() && t[0] != '.') t.insert(t.begin(), '.');
            exts_.push_back(t);
        }
    }

    // ---- управление окном ----
    void Open() {
        open_ = true;
        confirmed_ = false;
        overwriteAsk_ = false;
        if (rootDir_.empty() && curDir_.empty()) SetRootDir(".");
        if (curDir_.empty()) navigate(rootDir_);
    }

    void Close() { open_ = false; }

    bool IsOpen()      const { return open_; }
    bool HasSelected() const { return confirmed_; }

    void ClearSelected() {
        confirmed_ = false;
        confirmedPaths_.clear();
        selected_.clear();
        nameBuf_[0] = '\0';
    }

    void SetFilename(const std::string& name) {
        std::snprintf(nameBuf_, sizeof(nameBuf_), "%s", name.c_str());
    }

    std::vector<std::string> GetSelected() const { return confirmedPaths_; }

    std::string GetCurrentDir() const { return curDir_; }

    // Режим отображения: отдельное окно (по умолчанию) или встроенная
    // в текущее окно child-область с обводкой.
    void SetEmbedMode(bool enabled, ImVec2 size = ImVec2(0, 300)) {
        embedMode_ = enabled;
        embedSize_ = size;
    }

    // размер превью в пикселях (квадрат), только при флаге Thumbnails
    void SetThumbSize(int px) { thumbSize_ = px < 16 ? 16 : px; }

    // ---- рендер (вызывать каждый кадр, пока IsOpen) ----
    void Display() {
        if (!open_) return;

        if (embedMode_) {
            std::string id = title_ + "##embed";
            ImGui::BeginChild(id.c_str(), embedSize_, true, 0);
            if (ImGui::IsWindowAppearing()) overwriteAsk_ = false;
            renderBody();
            ImGui::EndChild();
            return;
        }

        ImGui::SetNextWindowSize(ImVec2(560, 480), ImGuiCond_FirstUseEver);
        if (!ImGui::Begin(title_.c_str(), &open_, ImGuiWindowFlags_NoCollapse)) {
            ImGui::End();
            return;
        }
        if (ImGui::IsWindowAppearing()) overwriteAsk_ = false;

        renderBody();

        ImGui::End();
    }

private:
    struct Entry {
        std::string name;
        bool        isDir  = false;
        bool        hidden = false;
        uint64_t    size   = 0;
    };

    // ---- утилиты путей ----
    static std::string cleanPath(const std::string& in) {
        std::string p = in;
        while (p.size() > 1 && p.back() == '/') p.pop_back();
        if (p.empty()) p = "/";
        return p;
    }

    static bool isSubpath(const std::string& p, const std::string& root) {
        if (root == "/") return true;
        return p.compare(0, root.size(), root) == 0 &&
               (p.size() == root.size() || p[root.size()] == '/');
    }

    static std::string parentDir(const std::string& p) {
        size_t pos = p.find_last_of('/');
        if (pos == std::string::npos) return "/";
        if (pos == 0) return "/";
        return p.substr(0, pos);
    }

    static std::string joinPath(const std::string& dir, const std::string& name) {
        if (dir == "/") return dir + name;
        return dir + "/" + name;
    }

    static std::string toLowerStr(std::string s) {
        std::transform(s.begin(), s.end(), s.begin(),
                       [](unsigned char c) { return (char)std::tolower(c); });
        return s;
    }

    static bool isImageFile(const std::string& name) {
        static const char* kImgExts[] =
            { ".png", ".jpg", ".jpeg", ".bmp", ".tga" };
        std::string lo = toLowerStr(name);
        for (auto e : kImgExts)
            if (lo.size() >= strlen(e) &&
                lo.compare(lo.size() - strlen(e), strlen(e), e) == 0)
                return true;
        return false;
    }

    static void humanSize(uint64_t b, char* out, size_t n) {
        if (b < 1024)
            std::snprintf(out, n, "%u B", (unsigned)b);
        else if (b < 1024ull * 1024)
            std::snprintf(out, n, "%.1f KB", (double)b / 1024.0);
        else if (b < 1024ull * 1024 * 1024)
            std::snprintf(out, n, "%.1f MB", (double)b / (1024.0 * 1024.0));
        else
            std::snprintf(out, n, "%.1f GB", (double)b / (1024.0 * 1024.0 * 1024.0));
    }

    // ---- сканирование и переходы ----
    bool extOk(const std::string& name) const {
        if (exts_.empty()) return true;
        std::string lo = toLowerStr(name);
        for (const auto& e : exts_)
            if (lo.size() >= e.size() &&
                lo.compare(lo.size() - e.size(), e.size(), e) == 0)
                return true;
        return false;
    }

    bool refresh(const std::string& path) {
        entries_.clear();
        scanError_ = false;

        DIR* d = opendir(path.c_str());
        if (!d) { scanError_ = true; return false; }

        struct dirent* ent;
        while ((ent = readdir(d))) {
            std::string n = ent->d_name;
            if (n == "." || n == "..") continue;

            bool hidden = (!n.empty() && n[0] == '.');
            if (hidden && !showHidden_) continue;

            Entry e;
            e.name   = n;
            e.hidden = hidden;

            std::string full = joinPath(path, n);
            struct stat st;
            if (stat(full.c_str(), &st) == 0) {
                e.isDir = S_ISDIR(st.st_mode);
                if (S_ISREG(st.st_mode)) e.size = (uint64_t)st.st_size;
            }
            if (!e.isDir && !extOk(n)) continue;
            entries_.push_back(std::move(e));
        }
        closedir(d);

        std::sort(entries_.begin(), entries_.end(), [](const Entry& a, const Entry& b) {
            if (a.isDir != b.isDir) return a.isDir;
            return toLowerStr(a.name) < toLowerStr(b.name);
        });
        return true;
    }

    bool canLeave(const std::string& p) const {
        if (p == "/") return false;
        if ((flags_ & LockRoot) && p == rootDir_) return false;
        return true;
    }

    void navigate(const std::string& raw) {
        std::string p = cleanPath(raw);
        if ((flags_ & LockRoot) && !isSubpath(p, rootDir_)) return;
        if (!refresh(p)) return;      // не уходим, если папка не читается
        curDir_ = p;
        selected_.clear();
        overwriteAsk_ = false;
        releaseThumbs();              // превью предыдущей папки больше не нужно
    }

    // ---- thumbnails (декод в фоне, upload на рендер-треде) ----
    struct ThumbJob {
        std::string path;
    };
    struct ThumbResult {
        std::string path;
        tex::DecodedImage img;
    };

    static void downscaleTo(tex::DecodedImage& img, int maxDim) {
        int w = img.width, h = img.height;
        int nw = w, nh = h;
        if (w > maxDim || h > maxDim) {
            double s = std::min((double)maxDim / w, (double)maxDim / h);
            nw = std::max(1, (int)std::lround(w * s));
            nh = std::max(1, (int)std::lround(h * s));
        }
        if (nw == w && nh == h) return;

        tex::DecodedImage out;
        out.pixels.resize((size_t)nw * nh * 4);
        out.width  = nw;
        out.height = nh;
        for (int y = 0; y < nh; ++y) {
            int sy0 = std::min(h - 1, (int)((int64_t)y * h / nh));
            int sy1 = std::max(sy0 + 1, (int)(((int64_t)(y + 1) * h) / nh));
            for (int x = 0; x < nw; ++x) {
                int sx0 = std::min(w - 1, (int)((int64_t)x * w / nw));
                int sx1 = std::max(sx0 + 1, (int)(((int64_t)(x + 1) * w) / nw));
                uint64_t r = 0, g = 0, b = 0, a = 0;
                int cnt = 0;
                for (int sy = sy0; sy < sy1; ++sy)
                    for (int sx = sx0; sx < sx1; ++sx) {
                        const unsigned char* p =
                            &img.pixels[((size_t)sy * w + sx) * 4];
                        r += p[0]; g += p[1]; b += p[2]; a += p[3]; ++cnt;
                    }
                unsigned char* q = &out.pixels[((size_t)y * nw + x) * 4];
                q[0] = (unsigned char)(r / cnt);
                q[1] = (unsigned char)(g / cnt);
                q[2] = (unsigned char)(b / cnt);
                q[3] = (unsigned char)(a / cnt);
            }
        }
        img = std::move(out);
    }

    void thumbWorkerLoop() {
        std::unique_lock<std::mutex> lk(thumbMx_);
        for (;;) {
            thumbCv_.wait(lk, [this] { return stopWorker_ || !thumbQueue_.empty(); });
            if (stopWorker_) return;
            std::string path = std::move(thumbQueue_.front().path);
            thumbQueue_.pop_front();
            lk.unlock();

            tex::DecodedImage dec;
            std::ifstream f(path, std::ios::binary);
            if (f.is_open()) {
                std::vector<unsigned char> data(
                    (std::istreambuf_iterator<char>(f)),
                    std::istreambuf_iterator<char>());
                f.close();
                if (!data.empty()) {
                    if (tex::decodeFromMemory(data.data(), data.size(), dec))
                        downscaleTo(dec, 192);
                }
            }

            lk.lock();
            thumbDone_.push_back(ThumbResult{ std::move(path), std::move(dec) });
        }
    }

    void requestThumb(const std::string& path) {
        if (!thumbFailed_.count(path) && !thumbQueued_.count(path) &&
            !thumbs_.count(path)) {
            thumbQueued_.insert(path);
            {
                std::lock_guard<std::mutex> lk(thumbMx_);
                thumbQueue_.push_back(ThumbJob{ path });
            }
            thumbCv_.notify_one();
            if (!thumbWorker_.joinable())
                thumbWorker_ = std::thread(&ImGuiFileBrowser::thumbWorkerLoop, this);
        }
    }

    // GL-вызовы только отсюда (рендер-тред): не более 2 upload за кадр
    void pumpThumbs() {
        int up = 0;
        while (up < 2) {
            ThumbResult res;
            {
                std::lock_guard<std::mutex> lk(thumbMx_);
                if (thumbDone_.empty()) return;
                res = std::move(thumbDone_.front());
                thumbDone_.pop_front();
            }
            thumbQueued_.erase(res.path);
            tex::LoadedTexture t;
            if (res.img.valid() && tex::upload(res.img, t)) {
                thumbs_[res.path] = t.id;
            } else {
                thumbFailed_.insert(res.path);
            }
            ++up;
        }
    }

    void releaseThumbs() {
        for (auto& kv : thumbs_) {
            tex::LoadedTexture t;
            t.id = kv.second;
            tex::release(t);
        }
        thumbs_.clear();
    }

    void drawThumb(const Entry& e) {
        std::string path = joinPath(curDir_, e.name);
        auto it = thumbs_.find(path);
        if (it != thumbs_.end() && it->second != 0) {
            ImGui::ImageButton("##th", (ImTextureID)(uintptr_t)it->second,
                               ImVec2((float)thumbSize_, (float)thumbSize_),
                               ImVec2(0, 0), ImVec2(1, 1), ImVec4(0, 0, 0, 0),
                               e.hidden ? ImVec4(1, 1, 1, 0.45f) : ImVec4(1, 1, 1, 1));
            return;
        }
        requestThumb(path);
        if (!ImGui::InvisibleButton("##th", ImVec2((float)thumbSize_, (float)thumbSize_))) {
            ImDrawList* dl = ImGui::GetWindowDrawList();
            ImVec2 p = ImGui::GetItemRectMin();
            ImVec2 q = ImGui::GetItemRectMax();
            ImU32 bg = ImGui::GetColorU32(ImGuiCol_FrameBg);
            ImU32 bd = ImGui::GetColorU32(ImGuiCol_TextDisabled);
            dl->AddRectFilled(p, q, bg);
            if (!thumbFailed_.count(path)) {
                float cy = (p.y + q.y) * 0.5f;
                dl->AddRect(ImVec2(p.x + 6, cy - 4), ImVec2(q.x - 6, cy + 4), bd, 2.0f);
                dl->AddLine(ImVec2((p.x + q.x) * 0.5f, cy - 4),
                            ImVec2((p.x + q.x) * 0.5f, cy + 4), bd);
            } else {
                dl->AddRect(p, q, bd, 2.0f);
                dl->AddLine(ImVec2(p.x + 6, q.y - 6), ImVec2(q.x - 6, p.y + 6), bd);
                dl->AddLine(ImVec2(p.x + 6, p.y + 6), ImVec2(q.x - 6, q.y - 6), bd);
            }
        }
    }

    // ---- выбор ----
    bool isSelected(const std::string& name) const {
        return std::find(selected_.begin(), selected_.end(), name) != selected_.end();
    }

    void confirmSelection() {
        confirmedPaths_.clear();
        if (flags_ & SaveMode) {
            std::string n = nameBuf_;
            if (n.empty()) return;
            std::string p = joinPath(curDir_, n);
            struct stat st;
            if (stat(p.c_str(), &st) == 0 && !overwriteAsk_) {
                overwriteAsk_ = true;
                return;
            }
            confirmedPaths_.push_back(std::move(p));
        } else {
            if (selected_.empty()) return;
            for (const auto& n : selected_)
                confirmedPaths_.push_back(joinPath(curDir_, n));
        }
        confirmed_ = true;
        open_ = false;
        overwriteAsk_ = false;
    }

    // ---- рендер-части ----
    void tintedText(const ImVec4& col, const std::string& s) {
        ImGui::PushStyleColor(ImGuiCol_Text, col);
        ImGui::TextUnformatted(s.c_str());
        ImGui::PopStyleColor();
    }

    void renderBody() {
        pumpThumbs();
        renderTopbar();
        renderBreadcrumbs();

        if (showNewFolder_) renderNewFolderRow();
        ImGui::Separator();

        renderEntries();
        renderFooter();
    }

    void renderTopbar() {
        std::string parent = parentDir(curDir_);
        if (canLeave(curDir_)) {
            if (ImGui::SmallButton("Up")) navigate(parent);
        } else {
            ImGui::PushStyleColor(ImGuiCol_Text, ImGui::GetStyleColorVec4(ImGuiCol_TextDisabled));
            ImGui::SmallButton("Up");
            ImGui::PopStyleColor();
        }
        ImGui::SameLine();
        if (ImGui::SmallButton("Home")) navigate(rootDir_.empty() ? curDir_ : rootDir_);

        ImGui::SameLine();
        if (ImGui::SmallButton("Refresh")) {
            if (!refresh(curDir_)) scanError_ = true;
        }

        ImGui::SameLine();
        if (ImGui::SmallButton(showHidden_ ? "Hidden*" : "Hidden")) {
            showHidden_ = !showHidden_;
            refresh(curDir_);
        }

        ImGui::SameLine();
        if (ImGui::SmallButton(showNewFolder_ ? "-dir" : "+dir"))
            showNewFolder_ = !showNewFolder_;

        float fw = ImGui::CalcTextSize("##filter12345678").x;
        ImGui::SameLine();
        ImGui::SetCursorPosX(ImGui::GetCursorPosX() + ImGui::GetContentRegionAvail().x - fw - 8);
        ImGui::PushItemWidth(fw);
        ImGui::InputTextWithHint("##filter", "filter", filterBuf_, sizeof(filterBuf_));
        ImGui::PopItemWidth();
    }

    void renderBreadcrumbs() {
        ImGui::PushID("##crumbs");
        if (curDir_ == "/") {
            ImGui::SmallButton("[root]");
            ImGui::PopID();
            return;
        }

        const bool abs = !curDir_.empty() && curDir_[0] == '/';
        std::vector<std::string> segs;
        size_t pos = abs ? 1 : 0;
        while (pos < curDir_.size()) {
            size_t nx = curDir_.find('/', pos);
            if (nx == std::string::npos) { segs.push_back(curDir_.substr(pos)); break; }
            if (nx > pos) segs.push_back(curDir_.substr(pos, nx - pos));
            pos = nx + 1;
        }

        std::string acc = abs ? std::string("/") : std::string();
        for (size_t i = 0; i < segs.size(); ++i) {
            acc = acc.empty() ? segs[i] : joinPath(acc, segs[i]);
            if ((flags_ & LockRoot) && !isSubpath(acc, rootDir_)) break;
            if (i) { ImGui::SameLine(); ImGui::TextUnformatted("/"); }
            ImGui::SameLine();
            std::string label = (abs && i == 0) ? std::string("[root]") : segs[i];
            if (ImGui::SmallButton(label.c_str())) navigate(acc);
        }
        ImGui::PopID();
    }

    void renderNewFolderRow() {
        ImGui::PushItemWidth(-160);
        ImGui::InputTextWithHint("##newdir", "new folder name", newFolderBuf_, sizeof(newFolderBuf_));
        ImGui::PopItemWidth();
        ImGui::SameLine();
        if (ImGui::SmallButton("Create")) {
            std::string n = newFolderBuf_;
            while (n.size() && (n.back() == ' ' || n.back() == '\t')) n.pop_back();
            if (!n.empty() && n != "." && n != "..") {
                std::string p = joinPath(curDir_, n);
                if (mkdir(p.c_str(), 0755) == 0) {
                    navigate(curDir_);
                    newFolderBuf_[0] = '\0';
                    showNewFolder_ = false;
                }
            }
        }
    }

    bool filterMatch(const Entry& e) const {
        if (!filterBuf_[0]) return true;
        return toLowerStr(e.name).find(toLowerStr(filterBuf_)) != std::string::npos;
    }

    void renderEntries() {
        if (!ImGui::BeginChild("##list", ImVec2(0, -ImGui::GetFrameHeightWithSpacing() * 2),
                               true, ImGuiWindowFlags_HorizontalScrollbar)) {
            ImGui::EndChild();
            return;
        }

        if (scanError_) {
            tintedText(ImVec4(1.0f, 0.4f, 0.4f, 1.0f), "(нет доступа к папке)");
            ImGui::EndChild();
            return;
        }

        const ImVec4 normalCol  = ImGui::GetStyleColorVec4(ImGuiCol_Text);
        ImVec4 dimCol           = normalCol; dimCol.w *= 0.45f;

        bool rows = false;
        if (canLeave(curDir_) && toLowerStr(filterBuf_)[0] == '\0') {
            rows = true;
            ImGui::PushID("##up");
            if (ImGui::Selectable("..", false)) navigate(parentDir(curDir_));
            ImGui::PopID();
        }

        for (size_t i = 0; i < entries_.size(); ++i) {
            const Entry& e = entries_[i];
            if (!filterMatch(e)) continue;
            rows = true;

            ImGui::PushID((int)i);

            if (e.isDir) {
                // имя всегда читаемым цветом: акцентный ButtonHovered в некоторых
                // темах сливается с фоном, из-за чего оставался один "<dir>"
                ImGui::PushStyleColor(ImGuiCol_Text, e.hidden ? dimCol : normalCol);
                float tagW = ImGui::CalcTextSize("<dir>").x;
                float rowW = ImGui::GetContentRegionAvail().x;
                if (ImGui::Selectable(e.name.c_str(), false, 0,
                                      ImVec2(std::max(10.0f, rowW - tagW - 8.0f), 0)))
                    navigate(joinPath(curDir_, e.name));
                ImGui::PopStyleColor();

                // мини-иконка папки сразу после имени
                {
                    ImDrawList* dl  = ImGui::GetWindowDrawList();
                    ImVec2 rmin = ImGui::GetItemRectMin();
                    float tx = rmin.x + ImGui::CalcTextSize(e.name.c_str()).x + 5.0f;
                    float cy = rmin.y + ImGui::GetTextLineHeight() * 0.5f;
                    ImU32 col = ImGui::GetColorU32(e.hidden ? ImGuiCol_TextDisabled
                                                            : ImGuiCol_ButtonHovered);
                    dl->AddRect (ImVec2(tx,      cy - 4), ImVec2(tx + 12, cy + 4), col, 2.0f);
                    dl->AddLine (ImVec2(tx,      cy - 2), ImVec2(tx +  5, cy - 2), col, 2.0f);
                }

                ImGui::SameLine();
                float w = ImGui::CalcTextSize("<dir>").x;
                ImGui::SetCursorPosX(ImGui::GetCursorPosX() + ImGui::GetContentRegionAvail().x - w);
                tintedText(dimCol, "<dir>");
            } else {
                bool sel = isSelected(e.name);
                float rowH  = 0.0f;
                bool widen  = false;
                if ((flags_ & Thumbnails) && isImageFile(e.name)) {
                    drawThumb(e);
                    ImGui::SameLine(0, 6);
                    rowH  = (float)thumbSize_;
                    widen = true;
                }
                ImGui::PushStyleColor(ImGuiCol_Text, e.hidden ? dimCol : normalCol);
                bool clicked = ImGui::Selectable(e.name.c_str(), sel, 0,
                                                 widen ? ImVec2(0, rowH) : ImVec2(0, 0));
                ImGui::PopStyleColor();

                if (clicked) {
                    if (flags_ & SelectMultiple) {
                        if (sel) selected_.erase(std::remove(selected_.begin(),
                                            selected_.end(), e.name), selected_.end());
                        else selected_.push_back(e.name);
                    } else {
                        selected_.assign(1, e.name);
                        if (flags_ & SaveMode)
                            std::snprintf(nameBuf_, sizeof(nameBuf_), "%s", e.name.c_str());
                    }
                }
                if (!e.isDir && sel && ImGui::IsItemHovered() && ImGui::IsMouseDoubleClicked(0) &&
                    !(flags_ & SelectMultiple)) {
                    confirmSelection();
                }

                char sz[32];
                humanSize(e.size, sz, sizeof(sz));
                ImGui::SameLine();
                float w = ImGui::CalcTextSize(sz).x;
                ImGui::SetCursorPosX(ImGui::GetCursorPosX() + ImGui::GetContentRegionAvail().x - w);
                ImGui::TextDisabled("%s", sz);
            }
            ImGui::PopID();
        }

        if (!rows) ImGui::TextDisabled("(пусто)");
        ImGui::EndChild();
    }

    void renderFooter() {
        ImGui::Separator();

        if (flags_ & SaveMode) {
            ImGui::PushItemWidth(-160);
            bool enter = ImGui::InputText("##savename", nameBuf_, sizeof(nameBuf_),
                                          ImGuiInputTextFlags_EnterReturnsTrue);
            ImGui::PopItemWidth();
            if (overwriteAsk_) {
                ImGui::SameLine();
                tintedText(ImVec4(1.0f, 0.6f, 0.2f, 1.0f), "файл существует:");
            }

            if (ImGui::Button(overwriteAsk_ ? "Перезаписать" : "Save") || enter)
                confirmSelection();
            ImGui::SameLine();
            if (ImGui::Button("Cancel")) { open_ = false; }
        } else {
            if (flags_ & SelectMultiple) {
                if (selected_.empty())
                    ImGui::TextDisabled("ничего не выбрано");
                else {
                    std::string list;
                    for (size_t i = 0; i < selected_.size() && i < 3; ++i) {
                        if (i) list += ", ";
                        list += selected_[i];
                    }
                    if (selected_.size() > 3) list += ", ...";
                    ImGui::Text("Выбрано %zu: %s", selected_.size(), list.c_str());
                }
            } else if (!selected_.empty()) {
                ImGui::Text("Выбран: %s", selected_[0].c_str());
            } else {
                ImGui::TextDisabled("выберите файл (клик по папке - войти)");
            }

            const bool canConfirm = !selected_.empty();
            if (!canConfirm) {
                ImGui::PushStyleColor(ImGuiCol_Text, ImGui::GetStyleColorVec4(ImGuiCol_TextDisabled));
                ImGui::SmallButton("Select");
                ImGui::PopStyleColor();
            } else if (ImGui::Button("Select")) {
                confirmSelection();
            }
            ImGui::SameLine();
            if (ImGui::Button("Cancel")) { open_ = false; }
        }
    }

    // ---- состояние ----
    std::string title_;
    int  flags_ = 0;
    bool open_  = false;
    bool confirmed_ = false;
    bool showHidden_ = false;
    bool showNewFolder_ = false;
    bool overwriteAsk_  = false;
    bool scanError_     = false;
    bool embedMode_     = false;
    ImVec2 embedSize_   = { 0, 300 };

    // thumbnails: потоковые очереди (mutex/CV), кэш GL-текстур только рендер-тред
    std::thread                 thumbWorker_;
    std::mutex                  thumbMx_;
    std::condition_variable     thumbCv_;
    std::deque<ThumbJob>        thumbQueue_;
    std::deque<ThumbResult>     thumbDone_;
    std::set<std::string>       thumbQueued_;
    bool                        stopWorker_ = false;
    std::map<std::string, GLuint> thumbs_;
    std::set<std::string>       thumbFailed_;
    int                         thumbSize_ = 56;

    std::string rootDir_;
    std::string curDir_;
    std::vector<Entry>        entries_;
    std::vector<std::string>  exts_;
    std::vector<std::string>  selected_;       // имена внутри curDir_
    std::vector<std::string>  confirmedPaths_; // полные пути выбранного

    char filterBuf_[128]    = {};
    char nameBuf_[512]      = {};
    char newFolderBuf_[128] = {};
};
