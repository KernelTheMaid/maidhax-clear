#include "ui/config/config_manager.hpp"
#include "ui/config/value_capture.hpp"
#include "core/module.hpp"
#include "core/module_registry.hpp"
#include "ui/notifications/notification_manager.hpp"
#include <imgui.h>
#include <nlohmann/json.hpp>
#include <cstdio>
#include <fstream>
#include <sys/stat.h>

using nlohmann::json;

namespace {

constexpr const char* kConfigsDir =
    "/storage/emulated/0/Android/data/com.catsbit.sandbox3d/files/configs";
constexpr const char* kPresetsDir =
    "/storage/emulated/0/Android/data/com.catsbit.sandbox3d/files/presets";

void ensureDir(const std::string& path) {
    std::string cur;
    for (size_t i = 0; i < path.size(); ++i) {
        cur += path[i];
        if (path[i] == '/' || i + 1 == path.size()) {
            if (cur.size() > 1) mkdir(cur.c_str(), 0777);
        }
    }
}

bool readTextFile(const std::string& path, std::string& out) {
    std::ifstream f(path, std::ios::binary);
    if (!f) return false;
    out.assign(std::istreambuf_iterator<char>(f), std::istreambuf_iterator<char>());
    return true;
}

bool writeTextFile(const std::string& path, const std::string& data) {
    std::ofstream f(path, std::ios::binary | std::ios::trunc);
    if (!f) return false;
    f << data;
    return f.good();
}

//json <-> CapturedValue -------------------------------------------------

json toJson(const maidhax::CapturedValue& v) {
    switch (v.type) {
        case maidhax::CapType::Bool:   return v.b;
        case maidhax::CapType::Int:    return v.i;
        case maidhax::CapType::Float:  return v.f;
        case maidhax::CapType::Float2:
        case maidhax::CapType::Float3:
        case maidhax::CapType::Float4: {
            int n = (v.type == maidhax::CapType::Float2) ? 2
                  : (v.type == maidhax::CapType::Float3) ? 3 : 4;
            json a = json::array();
            for (int k = 0; k < n; ++k) a.push_back(static_cast<double>(v.arr[k]));
            return a;
        }
        case maidhax::CapType::String: return v.s;
        default: return nullptr;
    }
}

maidhax::CapturedMap feedFromJson(const json& values) {
    maidhax::CapturedMap feed;
    if (!values.is_object()) return feed;

    for (auto it = values.begin(); it != values.end(); ++it) {
        const json& j = it.value();
        maidhax::CapturedValue v;

        if (j.is_boolean()) {
            v.type = maidhax::CapType::Bool;
            v.b = j.get<bool>();
        } else if (j.is_number_integer()) {
            v.type = maidhax::CapType::Int;
            v.i = j.get<long long>();
        } else if (j.is_number()) {
            v.type = maidhax::CapType::Float;
            v.f = j.get<double>();
        } else if (j.is_array() && j.size() >= 2 && j.size() <= 4) {
            bool allNum = true;
            for (const auto& e : j) allNum = allNum && e.is_number();
            if (!allNum) continue;
            v.type = (j.size() == 2) ? maidhax::CapType::Float2
                   : (j.size() == 3) ? maidhax::CapType::Float3
                                     : maidhax::CapType::Float4;
            int k = 0;
            for (const auto& e : j) v.arr[k++] = e.get<float>();
        } else if (j.is_string()) {
            v.type = maidhax::CapType::String;
            v.s = j.get<std::string>();
        } else {
            continue;
        }

        if (v.type != maidhax::CapType::Unknown)
            feed[it.key()] = std::move(v);
    }
    return feed;
}

// Capture-pass -----------------------------------------------------------

// Короткий offscreen disabled-рендер onRender() модуля. Виджеты отдают
// значения (Save) или принимают их из feed (Apply). Указатели живут только
// внутри этого рендера и нигде не сохраняются.
void runCapturePass(Module* m, maidhax::CapturedMap* sink, const maidhax::CapturedMap* feed) {
    std::string title = std::string("##cfgcap_") + std::string(m->name());
    ImGui::SetNextWindowPos(ImVec2(-20000.0f, -20000.0f), ImGuiCond_Always);
    ImGui::SetNextWindowSize(ImVec2(480, 700), ImGuiCond_Always);
    ImGui::PushID(static_cast<void*>(m));
    if (ImGui::Begin(title.c_str(), nullptr,
                     ImGuiWindowFlags_NoSavedSettings |
                     ImGuiWindowFlags_NoCollapse |
                     ImGuiWindowFlags_NoNav |
                     ImGuiWindowFlags_NoBringToFrontOnFocus |
                     ImGuiWindowFlags_NoFocusOnAppearing)) {
        ImGui::BeginDisabled();
        {
            maidhax::ValueCaptureSession::Purpose p;
            if (sink && feed)     p = maidhax::ValueCaptureSession::Scan;
            else if (sink)        p = maidhax::ValueCaptureSession::Save;
            else                  p = maidhax::ValueCaptureSession::Apply;
            maidhax::ValueCaptureSession session(p, sink, feed);
            m->onRender();
        }
        ImGui::EndDisabled();
    }
    ImGui::End();
    ImGui::PopID();
}

// Перебор «управляющих» bool/int значений: часть виджетов модуля не рисуется,
// пока другое поле в определённом состоянии (например, набор цветов в Name Hook
// при стиле «Gradient»). Прогоняем onRender с разными значениями управляющих
// полей и добавляем только НОВЫЕ label. В конце восстанавливаем исходные.
void exploreBranches(Module* m, maidhax::CapturedMap& snaps) {
    std::vector<std::pair<std::string, maidhax::CapturedValue>> controls;
    for (const auto& [label, v] : snaps)
        if (v.type == maidhax::CapType::Bool || v.type == maidhax::CapType::Int)
            controls.emplace_back(label, v);
    if (controls.empty()) return;
    if (controls.size() > 12) controls.resize(12);

    int passes = 0;
    for (const auto& [label, orig] : controls) {
        std::vector<maidhax::CapturedValue> cands;
        if (orig.type == maidhax::CapType::Bool) {
            for (bool b : {false, true})
                if (b != orig.b) {
                    maidhax::CapturedValue c; c.type = maidhax::CapType::Bool; c.b = b;
                    cands.push_back(c);
                }
        } else {
            for (int i : {0, 1, 2, 3})
                if (i != static_cast<int>(orig.i)) {
                    maidhax::CapturedValue c; c.type = maidhax::CapType::Int; c.i = i;
                    cands.push_back(c);
                }
        }

        for (const auto& cand : cands) {
            if (passes >= 24) break;
            maidhax::CapturedMap feed;
            feed[label] = cand;
            runCapturePass(m, &snaps, &feed);
            ++passes;
        }
        if (passes >= 24) break;
    }

    if (passes > 0) {
        maidhax::CapturedMap restore;
        for (const auto& [label, v] : controls)
            restore[label] = v;
        runCapturePass(m, nullptr, &restore);
    }
}

json serializeModule(Module* m) {
    json mj;
    mj["enabled"] = m->isEnabled();

    maidhax::CapturedMap snaps;
    runCapturePass(m, &snaps, nullptr);
    exploreBranches(m, snaps);

    json values = json::object();
    for (const auto& [label, v] : snaps)
        if (v.type != maidhax::CapType::Unknown) values[label] = toJson(v);
    mj["values"] = std::move(values);
    return mj;
}

Module* findModule(const std::string& name) {
    for (auto& m : ModuleRegistry::get().all())
        if (std::string(m->name()) == name) return m.get();
    return nullptr;
}

} // namespace

ConfigManager& ConfigManager::get() {
    static ConfigManager inst;
    return inst;
}

const char* ConfigManager::configsDir() { return kConfigsDir; }
const char* ConfigManager::presetsDir() { return kPresetsDir; }

ConfigManager::ConfigManager()
    : saveConfigBrowser_("Save config##cfg", ImGuiFileBrowser::SaveMode | ImGuiFileBrowser::LockRoot),
      loadConfigBrowser_("Load config##cfg", ImGuiFileBrowser::LockRoot) {
    ensureDir(kConfigsDir);
    ensureDir(kPresetsDir);
    saveConfigBrowser_.SetRootDir(kConfigsDir);
    saveConfigBrowser_.SetExtensions({".json"});
    loadConfigBrowser_.SetRootDir(kConfigsDir);
    loadConfigBrowser_.SetExtensions({".json"});
}

ConfigManager::PresetPanel& ConfigManager::panelFor(const std::string& moduleName) {
    auto it = presetPanels_.find(moduleName);
    if (it == presetPanels_.end()) {
        auto p = std::make_unique<PresetPanel>(moduleName);
        p->save.SetRootDir(kPresetsDir);
        p->save.SetExtensions({".json"});
        p->load.SetRootDir(kPresetsDir);
        p->load.SetExtensions({".json"});
        it = presetPanels_.emplace(moduleName, std::move(p)).first;
    }
    return *it->second;
}

// Config ------------------------------------------------------------------

bool ConfigManager::saveConfig(const std::string& path) {
    json out;
    out["version"] = 1;
    out["type"] = "config";

    json mods = json::object();
    for (auto& m : ModuleRegistry::get().all())
        mods[std::string(m->name())] = serializeModule(m.get());
    out["modules"] = std::move(mods);

    return writeTextFile(path, out.dump(2));
}

bool ConfigManager::loadConfig(const std::string& path, std::string& err) {
    std::string data;
    if (!readTextFile(path, data)) {
        err = "Cannot open file";
        return false;
    }

    json j = json::parse(data, nullptr, false);
    if (j.is_discarded() || !j.is_object() || !j.contains("modules")) {
        err = "Invalid config file";
        return false;
    }

    int applied = 0;
    for (auto it = j["modules"].begin(); it != j["modules"].end(); ++it) {
        Module* m = findModule(it.key());
        if (!m) continue;

        const json& mj = it.value();
        if (mj.is_object()) {
            maidhax::CapturedMap feed = feedFromJson(mj.value("values", json::object()));
            if (!feed.empty()) runCapturePass(m, nullptr, &feed);
            if (mj.contains("enabled") && mj["enabled"].is_boolean())
                m->setEnabled(mj["enabled"].get<bool>());
            ++applied;
        }
    }

    if (applied == 0) {
        err = "No modules matched";
        return false;
    }
    return true;
}

// Presets -----------------------------------------------------------------

bool ConfigManager::savePreset(Module* m, const std::string& path) {
    if (!m) return false;
    json out;
    out["version"] = 1;
    out["type"] = "preset";
    out["module"] = std::string(m->name());
    out["enabled"] = m->isEnabled();
    out["values"] = serializeModule(m)["values"];
    return writeTextFile(path, out.dump(2));
}

bool ConfigManager::loadPreset(Module* m, const std::string& path, std::string& err) {
    if (!m) {
        err = "No module";
        return false;
    }
    std::string data;
    if (!readTextFile(path, data)) {
        err = "Cannot open file";
        return false;
    }
    json j = json::parse(data, nullptr, false);
    if (j.is_discarded() || !j.is_object() || !j.contains("values")) {
        err = "Invalid preset file";
        return false;
    }
    maidhax::CapturedMap feed = feedFromJson(j["values"]);
    if (feed.empty()) {
        err = "No settings matched";
        return false;
    }
    runCapturePass(m, nullptr, &feed);
    if (j.contains("enabled") && j["enabled"].is_boolean())
        m->setEnabled(j["enabled"].get<bool>());
    return true;
}

// UI ----------------------------------------------------------------------

void ConfigManager::drawConfigUI() {
    ImGui::Separator();
    ImGui::TextDisabled("Configs");

    if (ImGui::SmallButton("Save config##cfg")) {
        saveConfigBrowser_.SetFilename("config.json");
        saveConfigBrowser_.Open();
    }
    ImGui::SameLine();
    if (ImGui::SmallButton("Load config##cfg")) {
        loadConfigBrowser_.Open();
    }

    saveConfigBrowser_.Display();
    loadConfigBrowser_.Display();

    if (saveConfigBrowser_.HasSelected()) {
        std::string path = saveConfigBrowser_.GetSelected()[0];
        saveConfigBrowser_.ClearSelected();
        if (saveConfig(path))
            NotificationManager::get().add("Config saved");
        else
            NotificationManager::get().add("Config save failed");
    }

    if (loadConfigBrowser_.HasSelected()) {
        std::string path = loadConfigBrowser_.GetSelected()[0];
        loadConfigBrowser_.ClearSelected();
        std::string err;
        if (loadConfig(path, err))
            NotificationManager::get().add("Config loaded");
        else
            NotificationManager::get().add("Config load failed: " + err);
    }
}

void ConfigManager::drawPresetUI(Module* m) {
    if (!m) return;

    std::string name(m->name());
    PresetPanel& p = panelFor(name);

    ImGui::Separator();
    ImGui::TextDisabled("Preset");
    ImGui::SameLine();

    if (ImGui::SmallButton("Save##preset")) {
        p.save.SetFilename(name + ".json");
        p.save.Open();
    }
    ImGui::SameLine();
    if (ImGui::SmallButton("Load##preset")) {
        p.load.Open();
    }

    p.save.Display();
    p.load.Display();

    if (p.save.HasSelected()) {
        std::string path = p.save.GetSelected()[0];
        p.save.ClearSelected();
        if (savePreset(m, path))
            NotificationManager::get().add("Preset saved");
        else
            NotificationManager::get().add("Preset save failed");
    }

    if (p.load.HasSelected()) {
        std::string path = p.load.GetSelected()[0];
        p.load.ClearSelected();
        std::string err;
        if (loadPreset(m, path, err))
            NotificationManager::get().add("Preset loaded");
        else
            NotificationManager::get().add("Preset load failed");
    }
}
