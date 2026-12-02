#pragma once
#include "ui/ImGuiFileBrowser.hpp"
#include "ui/config/capture_hooks.hpp"
#include <map>
#include <memory>
#include <string>

class Module;

// Система конфигов (все модули) и пресетов (один модуль).
//
// Параметры модулей не нужно переписывать под сериализацию: перед
// сохранением/загрузкой делается короткий offscreen disabled-рендер onRender()
// модуля (capture-pass), и ImGui-виджеты сами отдают/принимают значения
// своих полей (ui/config/value_capture).
class ConfigManager {
public:
    static ConfigManager& get();

    static const char* configsDir();
    static const char* presetsDir();

    // Вызывать из UI-кадра (внутри рендера меню): выполняют capture-pass.
    bool saveConfig(const std::string& path);
    bool loadConfig(const std::string& path, std::string& err);
    bool savePreset(Module* m, const std::string& path);
    bool loadPreset(Module* m, const std::string& path, std::string& err);

    // Секция "Configs" в Setting-табе меню.
    void drawConfigUI();

    // Строка пресетов в окне настроек модуля (ModuleManager::drawSettingsWindows).
    void drawPresetUI(Module* m);

private:
    ConfigManager();
    ConfigManager(const ConfigManager&) = delete;
    ConfigManager& operator=(const ConfigManager&) = delete;

    struct PresetPanel {
        ImGuiFileBrowser save;
        ImGuiFileBrowser load;
        explicit PresetPanel(const std::string& title)
            : save("Save preset - " + title + "##cfg", ImGuiFileBrowser::SaveMode | ImGuiFileBrowser::LockRoot),
              load("Load preset - " + title + "##cfg", ImGuiFileBrowser::LockRoot) {}
    };

    PresetPanel& panelFor(const std::string& moduleName);

    ImGuiFileBrowser saveConfigBrowser_;
    ImGuiFileBrowser loadConfigBrowser_;

    std::map<std::string, std::unique_ptr<PresetPanel>> presetPanels_;
};
