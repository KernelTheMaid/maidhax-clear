# Единая кодовая база: internal + external

Один и тот же общий код собирается в два артефакта с разным бекендом — без
портаций и дублирования.

## Сборка

```sh
./build.sh internal   # → build/libmaidhax.so         (интернал-библиотека)
./build.sh external   # → build/maidhax-external.zip  (zygisk-модуль для Magisk)
```

Что выбирает бекенд: `cmake -DMAIDHAX_BACKEND=internal|external` (в CMakeLists.txt).

## Как это устроено

```
src/
├── mod_main.cpp                  ← ЕДИНАЯ ФУНКЦИЯ МОДА (HAX_MAIN)
├── core/
│   ├── ...                       ← общий код: реестры модулей/хуков, менеджеры
│   └── backend/
│       ├── app.hpp               ← API бекендов (namespace hx)
│       └── app.cpp               ← общая реализация: ImGui-кадр, ввод, boot, потоки
└── backend/
    ├── internal/bootstrap.cpp    ← JNI/Dex-мост, Java-driven рендер/ввод
    └── external/
        ├── zygisk_main.cpp       ← Zygisk-вход (база: reveny/Zygisk-ImGui-Mod-Menu)
        └── render_hooks.cpp      ← eglSwapBuffers + InputConsumer хуки
```

- **Общий слой `hx::`** (`src/core/backend/app.hpp`) — единственный способ
  для общего кода взаимодействовать с платформой: `imguiInit/imguiFrame`,
  `feedTouch`, `bootCore`, `startThreads`.
- **Бекенды** только «подводят провода»: internal грузит Dex и отдаёт рендер
  Java-стороне; external грузится через Zygisk, вешает Dobby-хуки на
  `eglSwapBuffers` (рендер) и `InputConsumer::initializeMotionEvent` (ввод).
- Всё остальное (`src/modules/**`, `src/hooks/**`, `src/il2cpp/**`, `src/ui/**`,
  скрипты, аккаунт, сеть) — общий код, попадает в оба артефакта без изменений.

## Как писать фичи для обоих бекендов

Ничего специального делать не нужно. Модуль/хук регистрируется макросом
`REGISTER_MODULE(Type)` / `REGISTER_HOOK(Type)` — и он автоматически есть и в
интернале, и в экстернале. Твоя единая функция — `src/mod_main.cpp`:

```cpp
HAX_MAIN {
    // выполняется при старте в ОБОИХ бекендах
    LOGI("boot: %s", hx::backendName());
}
```

Если что-то принципиально невозможно в одном из бекендов:

```cpp
if (strcmp(hx::backendName(), "internal") == 0) { /* только internal */ }
```

Пример: скрин-клавиатура (`NativeKeyboardService*` в `Includes/utils.h`)
живёт в Dex-мосте, поэтому в external она no-op (флаг `g_nativeKeyboardAvailable`
ставит internal-bootstrap после загрузки Dex).

## Ограничения external-бекенда

- Ввод идёт через хук `InputConsumer::initializeMotionEvent` (как в базе
  reveny): события кормятся в ImGui, но **не поглощаются** — тапы по меню
  уходят и в игру. Поглощение на этом хуке ABI-хрупко; если захочешь —
  добавляй отдельный consume-хук в `render_hooks.cpp`.
- Меню рисуется поверх кадра игры (`eglSwapBuffers`), очистки кадра нет.
- Целевой пакет игры задаётся в `src/backend/external/zygisk_main.cpp`
  (`TARGET_PACKAGE`), сейчас `com.catsbit.sandbox3d`.

## Установка external

1. `./build.sh external` → `build/maidhax-external.zip`
2. Magisk → Модули → установить zip (нужен включённый Zygisk).
3. Запусти игру — в logcat по тегу `EpilogLib` видно весь boot.
