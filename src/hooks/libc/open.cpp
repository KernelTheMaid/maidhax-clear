#include "core/hooks/hook.hpp"
#include "core/hooks/hook_registry.hpp"
#include "libs/dobbyshit.h"
#include "Includes/log.h"
#include <fcntl.h>
#include <cstdarg>

namespace {
// Состояние хука — в безымянном namespace, чтобы не утекло наружу.
int (*g_orig_open)(const char*, int, ...) = nullptr;
void* g_target_open = nullptr;

// Это то, что вызывается ВМЕСТО open(). Сигнатура ДОЛЖНА совпадать с оригиналом.
int hook_open(const char* path, int flags, ...) {
    // Вытаскиваем mode только если O_CREAT — иначе UB
    mode_t mode = 0;
    if (flags & O_CREAT) {
        va_list ap; va_start(ap, flags);
        mode = va_arg(ap, mode_t);
        va_end(ap);
    }

    // Наша логика — здесь можно что угодно делать с path
    if (path) LOGI("open: %s", path);

    // Пробрасываем в оригинал
    return g_orig_open(path, flags, mode);
}
}  // namespace

class OpenHook : public Hook {
public:
    std::string_view name() const noexcept override { return "libc::open"; }
    int priority() const noexcept override { return 10; }   // раньше игровых

protected:
    bool doInstall() override {
        // Резолвим адрес функции в libc
        g_target_open = DobbySymbolResolver("libc.so", "open");
        if (!g_target_open) return false;

        // Ставим хук: target → hook_open, orig → g_orig_open
        return DobbyHook(g_target_open, (void*)hook_open, (void**)&g_orig_open) == 0;
    }

    void doUninstall() override {
        if (g_target_open) DobbyDestroy(g_target_open);
        g_target_open = nullptr;
    }
};
