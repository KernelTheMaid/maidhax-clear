#pragma once
#include <string_view>

class Menu {
public:
    virtual ~Menu() = default;

    virtual std::string_view name() const noexcept = 0;

    // Полная отрисовка меню. ImGui-контекст активен.
    // Внутри — своё окно и вызов ModuleManager::drawAll().
    virtual void render() = 0;

    // Состояние «открыто/закрыто» — на будущее, когда будет кнопка-тогл.
    // По умолчанию true (поверхность Java-стороны показывает/скрывает).
    bool isOpen() const noexcept { return open_; }
    void setOpen(bool v) noexcept { open_ = v; }
    void toggle() noexcept { open_ = !open_; }

protected:
    bool open_ = true;
};
