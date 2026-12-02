#pragma once
#include "core/hooks/hook.hpp"
#include <memory>
#include <vector>

class HookRegistry {
public:
    static HookRegistry& get();

    void add(std::unique_ptr<Hook> h);

    // Ставит все isReady() && !isInstalled(). Возвращает число новых установок.
    // Можно дёргать несколько раз — новые готовые подхватятся.
    int tryInstallReady();

    // Снять всё в обратном порядке (важно при выгрузке .so).
    void uninstallAll();

    const std::vector<std::unique_ptr<Hook>>& all() const noexcept { return hooks_; }

private:
    HookRegistry() = default;
    std::vector<std::unique_ptr<Hook>> hooks_;
    bool sorted_ = false;
};

#define REGISTER_HOOK(Type)                                          \
    namespace {                                                      \
        __attribute__((used))                                        \
        struct Type##_HookRegistrar {                                \
            Type##_HookRegistrar() {                                 \
                HookRegistry::get().add(std::make_unique<Type>());   \
            }                                                        \
        };                                                           \
        __attribute__((used))                                        \
        static Type##_HookRegistrar Type##_hook_registrar_instance;  \
    }
