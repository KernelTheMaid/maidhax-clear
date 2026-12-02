# Звуки (OpenSL ES)

Менеджер звука: `src/ui/sound/sound_manager.{hpp,cpp}` — синглтон `SoundManager::get()`.

- Инициализация OpenSL-движка ленивая (первый `play()`); уведомления играют звук при `NotificationManager::playSounds == true`, имя звука на тип берётся из активной темы (`notifSoundNotify/Warning/Error`).
- WAV из памяти: `registerSound(name, unsigned char* wav, len)`. Поддержка PCM 8/16/24/32-bit int, 32-bit float, 1-2 канала (в т.ч. WAVE_FORMAT_EXTENSIBLE).

## Звук из .h (как шрифты)

1. Сконвертировать WAV в заголовок:
   ```
   python3 scripts/wav_to_header.py мойзвук.wav src/ui/sounds/mysound.h snd_mysound_wav
   ```
2. Подключить в `src/ui/sound/sound_manager.cpp`:
   ```cpp
   #include "ui/sounds/mysound.h"
   ```
   и в конце `SoundManager::init()`:
   ```cpp
   registerSound("mysound", snd_mysound_wav, (unsigned int)sizeof(snd_mysound_wav));
   ```
3. Проиграть: `SoundManager::get().play("mysound");`

Встроенные: `notify`, `warning`, `error` (генерируются `scripts/gen_builtin_sounds.py`).

## Формат тела уведомления

Текст поддерживает richtext-цвета как в Unity: `Нагрузка <color=#7FE3A0>выросла</color>`, опционально альфа `#RRGGBBAA`. Закрывать `</color>` обязательно, вложенность не поддерживается.

## Цвета уведомлений из темы

`Theme` несёт `notifNotify / notifWarning / notifError / notifBorder` и `notifBg` (вектор: 1 цвет — сплошной фон, 2+ — горизонтальный градиент). Кастомные кнопки темы: `Theme::buttons` (label + коллбек), рендерятся в Setting-табе.
