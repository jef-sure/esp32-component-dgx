# Первые шаги

[English version](first-steps-en.md)

*Для кого: первая программа на DGX, с нуля. Пять небольших программ, каждая
на шаг дальше предыдущей, каждая сначала в окне на компьютере, потом на
плате.*

- [Шаг 0: ESP-IDF и первая сборка](#шаг-0-esp-idf-и-первая-сборка)
- [Шаг 1: экран и приветствие](#шаг-1-экран-и-приветствие)
- [Шаг 2: текст, который меняется](#шаг-2-текст-который-меняется)
- [Шаг 3: фигуры и цвета](#шаг-3-фигуры-и-цвета)
- [Шаг 4: движение без мерцания](#шаг-4-движение-без-мерцания)
- [Шаг 5: фото и значок](#шаг-5-фото-и-значок)
- [Куда дальше](#куда-дальше)

## Шаг 0: ESP-IDF и первая сборка

DGX — компонент ESP-IDF, среды Espressif для её чипов. Что нужно:

- **ESP-IDF 6.** Её ставит установщик Espressif, EIM, на Windows, Linux и
  macOS, или расширение ESP-IDF для VS Code, которое запускает тот же
  установщик.
- **Плата.** В шагах показана CYD, ESP32-2432S028R; любая другая плата из
  [jef-sure/boards](https://github.com/jef-sure/esp32-component-boards#the-boards)
  выполняет те же программы.
- **Для окна на компьютере,** которое показывает дисплей платы, пока платы
  нет: Linux или macOS с SDL2. В Debian и Ubuntu
  `sudo apt install build-essential libsdl2-dev libbsd-dev`. Программу для
  компьютера ESP-IDF собирает только на Linux и macOS: на Windows шаги идут
  сразу на плату или всё идёт в Linux под WSL2, см. ниже.

Все команды выполняются в терминале ESP-IDF, где отвечает
`idf.py --version`. Как его открыть, в VS Code или без него, и что делать,
когда VS Code спрашивает конфигурацию: [Getting started у
boards](https://github.com/jef-sure/esp32-component-boards/blob/main/docs/ru/getting-started.md).

Первая программа, в своей папке:

```sh
compote project create-from-example -p hello jef-sure/dgx:first_steps_1_hello
cd hello
```

На компьютере, в Linux или macOS: первая сборка идёт несколько минут,
ESP-IDF собирает и себя, потом открывается окно, в нём дисплей CYD.

```sh
idf.py build && build/host_cyd_s028r/first_steps_1_hello.elf
```

На плате, по USB, из любой системы:

```sh
idf.py --preset cyd_s028r build flash monitor
```

На Windows только так: просто `idf.py build` собирает программу для
компьютера, а её ESP-IDF там не собирает. `monitor` показывает, что печатает
программа; выход из него — Ctrl+].

**Windows с окном.** Linux под WSL2 выполняет всё из этих шагов так же, как
Linux: окно появляется на рабочем столе Windows через WSLg в Windows 11 и в
свежей Windows 10. Проекты держите в домашней папке Ubuntu, а не на диске
Windows в `/mnt/c`: там сборка идёт намного медленнее.

- В PowerShell: `wsl --install -d Ubuntu`, потом терминал Ubuntu.
- В Ubuntu: ESP-IDF 6 через EIM для Linux и строка `apt` выше.
- VS Code в Windows открывает папку Ubuntu своим расширением WSL: `code .`
  в терминале Ubuntu; расширение ESP-IDF ставится и на стороне WSL.
- Плата на USB принадлежит Windows; [usbipd-win](https://github.com/dorssel/usbipd-win)
  передаёт её в Linux. В PowerShell от администратора один раз:
  `usbipd bind --busid <busid>`, номер шины из `usbipd list`; потом после
  каждого подключения `usbipd attach --wsl --busid <busid>`. В Ubuntu плата —
  это `/dev/ttyUSB0` или `/dev/ttyACM0`.

## Шаг 1: экран и приветствие

![Приветствие в окне на компьютере](https://raw.githubusercontent.com/jef-sure/esp32-component-dgx/main/docs/images/first-steps-1.png)

Программа шага 0,
[first_steps_1_hello](https://github.com/jef-sure/esp32-component-dgx/tree/main/examples/first_steps_1_hello).
Она берёт дисплей платы, заливает его одним цветом и пишет приветствие
посередине.

```c
board_display_t display = {0};
board_display_init(&display);                      /* плата настраивает свой дисплей */
dgx_screen_t *screen = board_dgx_screen(&display); /* а DGX рисует на нём */
```

Программа нигде не называет ни вывода, ни драйвера: их знает
`jef-sure/boards` для выбранной платы. На другой плате тот же код рисует то
же самое, в размер её дисплея.

```c
const uint32_t paper = dgx_screen_rgb(screen, 25, 25, 112);
dgx_fill_rectangle(screen, 0, 0, screen->width, screen->height, paper);
```

Цвет делается для того экрана, на котором его рисуют, из красного,
зелёного и синего от 0 до 255: один дисплей берёт 16 бит на пиксель, другой
18 или 24. `dgx_fill_rectangle()` заливает весь экран: от левого верхнего
угла, `0, 0`, на всю ширину и высоту экрана.

```c
const dgx_font_context_t big = {.scr = screen, .font = &DejaVuSansBook32, .color = letters, .bg = paper, .flags = DGX_FONT_BG};
dgx_font_draw(&big, x, y, "Hello,");
```

Текст рисуется через контекст шрифта: экран, шрифт, цвет и бумага. `y` —
базовая линия, на которой буквы стоят, а не их верх. `dgx_font_bounds()`
сначала измеряет текст, и программа ставит его середину в середину экрана.

**Сделай по-своему.** Впиши своё имя в `NAME`, свои цвета в `PAPER` и
`INK` и снова `idf.py build`.

**Мягкие буквы и свой язык** — когда захочется. В шрифте, который идёт с
DGX, английские буквы и жёсткие края: каждый пиксель либо краска, либо
бумага. Шрифт, который сборка делает из шрифтов компьютера, может быть с
мягкими краями, на маленьком дисплее это выглядит как более мелкий пиксель,
и с буквами любого языка. Для него сборке нужны компилятор C для
компьютера, FreeType, fontconfig и шрифты DejaVu; в Debian и Ubuntu:

```sh
sudo apt install libfreetype-dev pkg-config fontconfig fonts-dejavu-core
```

На Windows такая сборка идёт в Linux под WSL2, как выше.

Потом убери `#` в начале строки в `main/CMakeLists.txt`:

```cmake
dgx_font_need(greeting SIZE 32px POSTSCRIPT DejaVuSans BITS 4 LETTERS " !,.-'ABC...xyzАБВ...эюя")
```

Она просит DejaVu Sans в 32 пикселя только с перечисленными буквами;
`BITS 4` хранит, какую часть каждого пикселя закрывает буква. После
`idf.py build` программа находит шрифт, `dgx_font_greeting`, и пишет
приветствие им; бумага, которую она называет, — то, с чем смешиваются
мягкие края: дисплей не может сказать, что лежит под буквой. Имя на другом
языке — допиши его буквы в `LETTERS`. Подробнее о таких шрифтах:
[Шрифты для программы](fonts-ru.md).

**Другая плата.** Её имя из [списка
плат](https://github.com/jef-sure/esp32-component-boards#the-boards):

```sh
python3 managed_components/jef-sure__boards/tools/board_select.py <плата> .
idf.py --preset <плата> build flash monitor
```

Если картинка вышла зеркальной, вверх ногами или в чужих цветах, неверны
данные платы в boards, а не программа: [Если картинка выглядит
неправильно](cookbook-ru.md#если-картинка-выглядит-неправильно) объясняет,
что значит каждый признак.

Каждый следующий шаг — своя программа, она делается так же, как первая:

```sh
compote project create-from-example -p text jef-sure/dgx:first_steps_2_text
```

## Шаг 2: текст, который меняется

![Время и касания в окне на компьютере](https://raw.githubusercontent.com/jef-sure/esp32-component-dgx/main/docs/images/first-steps-2.png)

[first_steps_2_text](https://github.com/jef-sure/esp32-component-dgx/tree/main/examples/first_steps_2_text): время с запуска, раз в
секунду, и число касаний дисплея. На компьютере палец заменяет мышь.

```c
const dgx_font_context_t value = {.scr = screen, .font = &IBMPlexMonoMedium28, .color = ink, .bg = paper, .flags = DGX_FONT_FILL};
```

Значение, которое меняется, пишется поверх прежнего на том же месте. Чисто
выходит благодаря двум вещам. Все цифры шрифта одной ширины, поэтому `10:59`
и `11:00` занимают одно место. `DGX_FONT_FILL` заливает клетку текста цветом
`bg` раньше, чем на неё ложатся буквы, и старое значение уходит вместе с
этой заливкой, а не отдельным стиранием, которое дисплей успел бы показать.

```c
dgx_di_pointer_read(fingers, now_ms);
const bool down = dgx_di_pointer_first(fingers, &x, &y);
if (down && !was_down) ++taps;
```

Пальцы приходят от сенсорной панели платы, в пикселях дисплея:
`board_touch_start()` настраивает панель, `board_dgx_di_pointer()` даёт
пальцы, их читают раз в 20 мс. Касание — палец, который лежит сейчас и не
лежал при прошлом чтении. На плате без сенсорной панели собирается та же
программа, только без этой части.

**Сделай по-своему.** Поменяй надписи над значениями, показывай только часы
и минуты, считай что-нибудь другое.

## Шаг 3: фигуры и цвета

![Дом, дерево, солнце и флаг в окне на компьютере](https://raw.githubusercontent.com/jef-sure/esp32-component-dgx/main/docs/images/first-steps-3.png)

[first_steps_3_shapes](https://github.com/jef-sure/esp32-component-dgx/tree/main/examples/first_steps_3_shapes): картинка из фигур DGX.

```c
dgx_fill_rectangle(screen, x, y, width, height, color); /* от левого верхнего угла */
dgx_fill_circle(screen, x, y, radius, color);           /* по середине */
dgx_fill_triangle(screen, x1, y1, x2, y2, x3, y3, color);
dgx_draw_line(screen, x1, y1, x2, y2, color);
```

`fill` закрашивает фигуру целиком, `draw` рисует её контур. Все размеры и
места считаются от размера экрана, `screen->width` и `screen->height`,
поэтому картинка заполняет дисплей любого размера.

```c
#define RGB(r, g, b) dgx_screen_rgb(screen, r, g, b)
dgx_fill_circle(screen, x, y, r, DGX_GOLD(RGB));
```

У цветов имена из CSS: `DGX_GOLD`, `DGX_SKYBLUE`, `DGX_FORESTGREEN`. Такое
имя принимает способ сделать цвет: здесь `RGB`, который делает его для этого
экрана, поэтому одно и то же имя верно на дисплее с 16, 18 или 24 битами на
пиксель.

**Сделай по-своему.** В `flag()` нарисован флаг Советского Союза: красное
полотнище, а серп, молот и звезда сделаны из дуги, толстых линий и линий,
расставлены по его положению и нарисованы крупнее, чем там сказано: у
маленькой картинки свои правила.
Нарисуй там флаг своей страны или добавь забор, облако, второй дом.

## Шаг 4: движение без мерцания

![Мячик в окне на компьютере](https://raw.githubusercontent.com/jef-sure/esp32-component-dgx/main/docs/images/first-steps-4.png)

[first_steps_4_motion](https://github.com/jef-sure/esp32-component-dgx/tree/main/examples/first_steps_4_motion): мячик летает по экрану и
отскакивает от краёв; касание бросает его к пальцу.

Мячик, который двигают прямо на дисплее, мигает: его стирают на старом
месте и рисуют на новом, и на миг дисплей показывает место без него. Поэтому
каждый кадр сначала рисуется в памяти и уходит на дисплей одним куском.

```c
dgx_screen_t *piece = dgx_vscreen_init(side, side, screen->color_bits, screen->rgb_order);
...
dgx_fill_rectangle(piece, 0, 0, side, side, paper);        /* бумага */
dgx_fill_circle(piece, nx - left, ny - top, RADIUS, ball); /* мячик там, где он сейчас */
dgx_vscreen_to_screen(screen, left, top, piece, 0);        /* на дисплей, сразу */
```

Виртуальный экран — экран в памяти: DGX рисует на нём, как на дисплее. Этот
маленький, с мячик и путь, который тот проходит за кадр, вокруг, поэтому он
накрывает и старое место мячика, и новое. Его заливают бумагой, рисуют в нём
мячик и отправляют на дисплей в точку `left`, `top`: старый мячик пропадает,
а новый появляется сразу. Целый кадр 320x240 занял бы 150 КБ памяти, а этот
кусок — несколько. Виртуальные экраны включает `CONFIG_DGX_ENABLE_VSCREEN` в
`sdkconfig.defaults` программы.

**Сделай по-своему.** Мячик больше или быстрее, отскок, который каждый раз
теряет часть скорости, два мячика.

## Шаг 5: фото и значок

![Фото, значок и подпись в окне на компьютере](https://raw.githubusercontent.com/jef-sure/esp32-component-dgx/main/docs/images/first-steps-5.png)

[first_steps_5_pictures](https://github.com/jef-sure/esp32-component-dgx/tree/main/examples/first_steps_5_pictures): фото JPEG такого
размера, какой помещается на экран, и поверх его низа полоса со значком и
подписью.

```c
dgx_jpeg_t jpeg = {.data = photo, .size = photo_size, .reduce = 1};
dgx_jpeg_size(&jpeg, &w, &h);
while (jpeg.reduce < 8 && (w / jpeg.reduce > screen->width || h / jpeg.reduce > screen->height)) jpeg.reduce *= 2;
dgx_jpeg_draw(screen, (screen->width - w / jpeg.reduce) / 2, (screen->height - h / jpeg.reduce) / 2, &jpeg, 0);
```

Фото вкладывается в прошивку как есть, `EMBED_FILES photo.jpg` в
`main/CMakeLists.txt`, и декодируется на плате. Его размер берётся из
заголовка; при декодировании оно уменьшается в 1, 2, 4 или 8 раз, в самое
меньшее число раз, при котором помещается, и уходит на дисплей по кускам,
никогда не целиком в памяти: фото 1280x960 на плате без PSRAM.

```cmake
dgx_image_need(icon PNG icon.png BITS 4 MASK)
```

Значок делается при сборке программы из своего PNG: маска в 4 бита, какую
часть каждого пикселя он закрывает. Он рисуется с `DGX_IMAGE_SILHOUETTE`
одним цветом, его мягкие края смешиваются с бумагой, как буквы в шаге 1.

**Сделай по-своему.** Своё фото в `main/photo.jpg`, свой значок, PNG с
прозрачностью, в `main/icon.png`, свою подпись в `WORDS`.

## Куда дальше

- **[Рецепты](cookbook-ru.md):** короткие ответы по тому, что нужно сделать:
  мелкие задачи любой программы — кнопка, полоса прогресса, перенос текста по
  ширине, приглушённая подсветка — и рецепты по темам, от шрифтов до
  рукописного текста, почти у каждого пример, который можно запустить.
- **[Примеры](../examples)** по темам и каждый вызов в
  [справочнике API](api-ru.md).
- **Прибор с экранами и настройками,** значения из других задач, кнопки и
  ползунки: [jef-sure/dgx-ui](https://github.com/jef-sure/esp32-component-dgx-ui).
- **Игра:** [jef-sure/dgx-ge](https://github.com/jef-sure/esp32-component-dgx-ge).
- **Уже привык к LVGL:** [jef-sure/dgx-lvgl](https://github.com/jef-sure/esp32-component-dgx-lvgl).
- **Платы нет в каталоге:** [добавление
  платы](https://github.com/jef-sure/esp32-component-boards/blob/main/docs/ru/adding-a-board.md)
  в boards.
