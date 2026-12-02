#pragma once
#include "ui/menu.hpp"
#include <memory>
#include <vector>

class MenuRegistry {
public:
    static MenuRegistry& get();

    void add(std::unique_ptr<Menu> m);

    Menu* active();
    void setActive(std::string_view name);

    // Рендерит активное меню, если isOpen().
    void render();

    const std::vector<std::unique_ptr<Menu>>& all() const noexcept { return menus_; }

private:
    MenuRegistry() = default;
    std::vector<std::unique_ptr<Menu>> menus_;
    int active_ = -1;
};

#define REGISTER_MENU(Type)                                          \
    namespace {                                                      \
        __attribute__((used))                                        \
        struct Type##_MenuRegistrar {                                \
            Type##_MenuRegistrar() {                                 \
                MenuRegistry::get().add(std::make_unique<Type>());   \
            }                                                        \
        };                                                           \
        __attribute__((used))                                        \
        static Type##_MenuRegistrar Type##_menu_registrar_instance;  \
    }
