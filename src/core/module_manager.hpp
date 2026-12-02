#pragma once

class ModuleManager {
public:
    // Тик всех включённых модулей (вызывает onTick).
    static void tickAll();

    // Рисует список всех модулей с чекбоксами, сгруппированный по категориям.
    // Вызывать из Menu::render() с активным ImGui-контекстом.
    static void drawAll();
    
    static void drawPage(int page, int subpage);

    // Отдельные окна настроек открытых модулей — зовётся в конце drawAll/drawPage.
    static void drawSettingsWindows();
};
