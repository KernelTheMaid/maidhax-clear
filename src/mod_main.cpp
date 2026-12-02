// ---------------------------------------------------------------------------
// ЕДИНАЯ ТОЧКА ВХОДА МОДА. Компилируется в оба артефакта:
//   ./build.sh internal → libmaidhax.so        (интернал-библиотека)
//   ./build.sh external → maidhax-external.zip (zygisk-модуль)
//
// Модули/хуки/меню регистрируются сами через REGISTER_MODULE / REGISTER_HOOK.
// Сюда пиши только то, что должно выполняться при старте в обоих бекендах.
// ---------------------------------------------------------------------------
#include "core/backend/app.hpp"
#include "Includes/log.h"

HAX_MAIN {
    LOGI("maidhax boot: %s backend", hx::backendName());
}
