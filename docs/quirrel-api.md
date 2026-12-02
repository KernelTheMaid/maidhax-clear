# Quirrel API (maidhax SDK)

Quirrel — скриптовый движок maidhax (форк Squirrel 4.0 от Gaijin Entertainment, **не путать
с оригинальным Squirrel 3.x**). Скрипты кладутся в:

```
/storage/emulated/0/Android/data/com.catsbit.sandbox3d/files/scripts/*.nut
```

Скрипты грузятся автоматически на первом кадре. Кнопка **Reload scripts** в модуле
`Scripting` пересоздаёт VM и запускает всё заново.

## Отличия Quirrel 4 от Squirrel 3 (важно!)

1. **Все имена резолвятся на этапе компиляции.** Нельзя просто написать
   `myvar = 5` — будет ошибка компиляции `Unknown variable [myvar]`.
   Объявляй глобалы через `::`:

   ```squirrel
   ::counter <- 0;
   counter = counter + 1;  // ошибка! counter не в bindings
   ::counter = ::counter + 1;  // ок
   ```

   Внутри одного скрипта к глобалу, объявленному через `::`, тоже обращайся как `::counter`.

2. **Чтение несуществующего ключа кидает ошибку.** Поэтому для «мягких» глобалов
   используй `MaidHax.get` / `MaidHax.set` (см. ниже).

3. **Стдлиб плоская** (без неймспейсов): `print`, `format`, `strip`, `sin`, `cos`,
   `abs`, `min`, `max`, `clamp`, `rand`, `PI`, `RAND_MAX` и т.д. `math.sin(...)`
   → просто `sin(...)`.

4. Поля класса внутри методов — только через `this.field`.

Логи движка в logcat по тегу `Quirrel`.

## MaidHax API

| Функция | Описание |
|---|---|
| `MaidHax.enableModule(name, enabled)` | вкл/выкл модуль по имени («God», «Speed», …), `bool` |
| `MaidHax.toggleModule(name)` | переключить модуль |
| `MaidHax.isModuleEnabled(name)` | состояние модуля |
| `MaidHax.moduleNames()` | массив имён всех модулей |
| `MaidHax.notify(text, [level])` | нотификация в UI; level: 0 = info, 1 = warning, 2 = error |
| `MaidHax.log(text)` | текст в logcat |
| `MaidHax.screenWidth()` / `screenHeight()` | размер экрана |
| `MaidHax.fps()` | текущий FPS |
| `MaidHax.time()` | время в миллисекундах (epoch) |
| `MaidHax.color(r, g, b, [a])` | упаковывает цвет (0–255) в int для draw-функций |
| `MaidHax.get(name, [default])` | значение глобала или default (не кидает ошибок) |
| `MaidHax.set(name, value)` | записать глобал (создаёт при отсутствии) |
| `MaidHax.onDraw(fn)` | зарегистрировать колбэк на каждый кадр ImGui |
| `MaidHax.onTick(fn)` | колбэк на каждый игровой тик |
| `MaidHax.off(id)` | снять колбэк по id, который вернул onDraw/onTick |
| `MaidHax.VERSION` | версия Quirrel API |

Колбэки изолированы: скрипт, упавший в `onDraw`, снимается с рендера, остальные
продолжают работать.

## Рисование (ImGui draw list)

Доступно только внутри `onDraw` (используется background draw list ImGui —
рисует поверх мира, под меню).

| Функция | Описание |
|---|---|
| `draw.text(str, x, y, [size], [color])` | текст (дефолт size = 20) |
| `draw.rect(x, y, w, h, [thickness], [color])` | контур прямоугольника |
| `draw.rectFilled(x, y, w, h, [color])` | залитый прямоугольник |
| `draw.line(x1, y1, x2, y2, [thickness], [color])` | линия |
| `draw.circle(x, y, r, [segments], [thickness], [color])` | окружность |
| `draw.circleFilled(x, y, r, [segments], [color])` | залитая окружность |
| `draw.triangle(x1, y1, x2, y2, x3, y3, [thickness], [color])` | треугольник |
| `draw.triangleFilled(...)` | залитый треугольник |
| `draw.polyline(points, [thickness], [closed], [color])` | ломаная; points — массив таблиц `{x, y}` |

Цвета: `MaidHax.color(255, 0, 0, 200)` — можно передавать последним аргументом.

## Пример: вотермарка

```squirrel
::wm <- "maidhax | my own watermark";
::start <- MaidHax.time();

MaidHax.onDraw(function() {
    local d = MaidHax.draw;
    local w = 240, h = 44, x = 24, y = 16;

    d.rectFilled(x, y, w, h, MaidHax.color(12, 12, 16, 200));
    d.rect(x, y, w, h, 1, MaidHax.color(60, 200, 255, 220));
    d.text(::wm, x + 14, y + 9, 22, MaidHax.color(60, 200, 255, 255));

    local sec = (MaidHax.time() - ::start) / 1000.0;
    d.text(format("uptime %.1fs | %.0f fps", sec, MaidHax.fps()),
           x + 14, y + 26, 14, MaidHax.color(255, 255, 255, 160));
});
```

Больше примеров — в `scripts/examples/` репозитория.
