#pragma once
// ---------------------------------------------------------------------------
// Единый слой между бекендами (internal .so / external zygisk-модуль).
// Общий код мода вызывает только функции из namespace hx.
//
// Бекенды:
//   src/backend/internal/bootstrap.cpp  — JNI/Dex-инициализация, Java-driven рендер
//   src/backend/external/zygisk_main.cpp — Zygisk-вход, EGL/input-хуки
//
// Единая точка входа мода — HAX_MAIN в src/mod_main.cpp (собирается в оба).
// ---------------------------------------------------------------------------
#include <string>

namespace hx {

// --- идентификация бекенда -------------------------------------------------
const char* backendName();          // "internal" | "external"
void setBackendName(const char* n); // вызывает только bootstrap бекенда

inline constexpr const char* kVersion = "1.0"; // версия мода (вотермарк, module.prop)

// --- ImGui (общая реализация в app.cpp) -------------------------------------
void imguiInit();                   // контекст, шрифты, темы. Идемпотентный.
void imguiResize(int w, int h);     // дешёвый, можно звать каждый кадр
void imguiFrame();                  // полный кадр: NewFrame → отрисовка → Render
bool imguiReady();
int  screenWidth();
int  screenHeight();

// --- ввод -------------------------------------------------------------------
// action: 0=DOWN, 1=UP, 2=MOVE, 3=CANCEL (как в MotionEvent)
// возвращает true, если событие ушло в меню.
bool feedTouch(int action, float x, float y);
// попадает ли точка в какое-нибудь окно ImGui (для поглощения тача бекендом)
bool wantMouse(float x, float y);

// --- общий boot (curl, script, хуки, потоки) ---------------------------------
void bootCore();      // curl_global_init, script::init, первая установка хуков
void startThreads();  // hacks (il2cpp/gameFuncs/хуки) + auth потоки

namespace detail {
// вызывает maidhax_main() из mod_main.cpp ровно один раз
void runMain();
} // namespace detail

// ---------------------------------------------------------------------------
// ЕДИНАЯ ФУНКЦИЯ МОДА. Тело пишешь один раз — компилится в оба артефакта:
//   ./build.sh internal → libmaidhax.so       (интернал-библиотека)
//   ./build.sh external → maidhax-external.zip (zygisk-модуль)
//
// Пример:
//   HAX_MAIN {
//       LOGI("maidhax boot: %s backend", hx::backendName());
//       // регистрировать модули/хуки не нужно — REGISTER_MODULE/REGISTER_HOOK
//       // срабатывают сами. Сюда — только то, что должно быть в обоих бекендах.
//   }
// ---------------------------------------------------------------------------
#define HAX_MAIN void hx::maidhax_main()
void maidhax_main();

} // namespace hx
