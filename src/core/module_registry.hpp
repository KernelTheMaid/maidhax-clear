#pragma once
#include "core/module.hpp"
#include <memory>
#include <vector>
#include <imgui.h>

class ModuleRegistry {
public:
    static ModuleRegistry& get();

    void add(std::unique_ptr<Module> m);

    // Тик всех включённых модулей. Зови раз в кадр из overlay.
    void tickAll();

    // Рендер UI всех модулей. Зови из Menu, сгруппировав по category().
    void renderAll();
    
    void drawAll(ImDrawList* dl);
    void windowAll();
    // Снять всё (для onDisable) — из деструктора.
    void disableAll();

    const std::vector<std::unique_ptr<Module>>& all() const noexcept { return modules_; }

    template <typename T>
    T* find() {
        for (auto& m : modules_)
            if (auto* p = dynamic_cast<T*>(m.get())) return p;
        return nullptr;
    }

private:
    ModuleRegistry() = default;
    std::vector<std::unique_ptr<Module>> modules_;
    bool sorted_ = false;
};

#define REGISTER_MODULE(Type)                                          \
    namespace {                                                        \
        __attribute__((used))                                          \
        struct Type##_ModuleRegistrar {                                \
            Type##_ModuleRegistrar() {                                 \
                ModuleRegistry::get().add(std::make_unique<Type>());   \
            }                                                          \
        };                                                             \
        __attribute__((used))                                          \
        static Type##_ModuleRegistrar Type##_module_registrar_instance; \
    }
