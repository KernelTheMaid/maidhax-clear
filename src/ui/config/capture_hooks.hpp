#pragma once

// Мост между vendored ImGui и системой конфигов/пресетов.
//
// Виджеты вызывают capture_record() с label и указателем на привязанную
// переменную. Активная сессия (ValueCaptureSession) либо снимает снимок
// значения (сохранение конфига/пресета), либо проталкивает значение из
// загруженного json в переменную (загрузка). Вне сессии — no-op.

namespace maidhax {

enum class CapType : unsigned char {
    Unknown = 0,
    Bool,
    Int,
    Float,
    Float2,
    Float3,
    Float4,
    String,
};

void capture_record(const char* label, CapType type, void* ptr);

// Активна ли capture-сессия или режим сохранения/применения конфига (для
// TreeNodeBehavior — всё свёрнутое дерево раскрывается во время capture-pass).
bool capture_force_open_nodes();

} // namespace maidhax
