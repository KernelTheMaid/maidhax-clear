# Конфиги и пресеты

## Пути
- Конфиги: `/storage/emulated/0/Android/data/com.catsbit.sandbox3d/files/configs`
- Пресеты: `/storage/emulated/0/Android/data/com.catsbit.sandbox3d/files/presets`

Папки создаются автоматически при первом обращении к `ConfigManager::get()`.

## Как это работает
Модули не нужно переписывать под сериализацию. Перед сохранением/загрузкой
делается короткий offscreen disabled-рендер `onRender()` модуля
(capture-pass, `src/ui/config/config_manager.cpp: runCapturePass`).
Перехваченные ImGui-виджеты (Checkbox, Slider, Drag, Input, Combo, ColorEdit
— точки вызова в `ImGui/imgui_widgets.cpp`, текстовые поля — хелперы
`ImGui_InputText*Android` в `Includes/utils.h`) отдают label и указатель на
привязанное поле, и система:

- **Save** — снимает снимок значения по label;
- **Apply** — проталкивает значение из загруженного json в то же поле.

Указатели используются только внутри capture-pass, нигде не хранятся.

UI:
- Configs — вкладка Setting основного меню (сохранить/загрузить всё сразу).
- Preset — строка внизу любого окна настроек модуля (сохранить/загрузить
  параметры одного модуля).

## Формат файла
Конфиг:
```json
{
  "version": 1,
  "type": "config",
  "modules": {
    "Speed Hack": {
      "enabled": true,
      "values": { "Notify on block": 2.0 }
    }
  }
}
```

Пресет — то же самое, но для одного модуля:
```json
{
  "version": 1,
  "type": "preset",
  "module": "Speed Hack",
  "enabled": true,
  "values": { "Notify on block": 2.0 }
}
```

Поддерживаемые типы значений: bool, int, float, float[2..4], string
(текстовые поля через `ImGui_InputTextAndroid`).

## Не нужно ничего предварительно открывать
Сохранение/загрузка полностью независимы от состояния UI:
- окна настроек модулей не должны быть открыты — каждый модуль рендерится
  offscreen в момент сохранения/загрузки (capture-pass);
- свёрнутые CollapsingHeader/TreeNode на время capture-pass раскрываются;
- ветки, скрытые значениями других полей (например, набор цветов в Name Hook
  при стиле «Gradient»), захватываются перебором управляющих bool/int полей
  (false/true и 0..3) с восстановлением исходных значений в конце.

## Ограничения
- Виджеты с неуникальными для модуля label (внутри циклов) перезаписывают
  друг друга — в json попадает последнее значение.
- Значения под активной вкладкой ImGui::TabBar не захватываются для
  неактивных вкладок.
