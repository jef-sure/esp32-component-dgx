# DGX

[English version](https://github.com/jef-sure/esp32-component-dgx/blob/main/README.md)

<picture>
  <source media="(prefers-color-scheme: dark)" srcset="https://raw.githubusercontent.com/jef-sure/esp32-component-dgx/main/docs/images/banner-dark.png">
  <img src="https://raw.githubusercontent.com/jef-sure/esp32-component-dgx/main/docs/images/banner-light.png" width="800" alt="DGX: графика дисплеев для микроконтроллеров, нарисовано самой DGX">
</picture>

DGX — графический тулкит для микроконтроллеров. Я начал писать его много лет
назад, когда почти все брали Adafruit GFX или TFT_eSPI, а мне хотелось
библиотеку по своему вкусу: чтобы шина, экран и рисование были чётко
разделены, не было скрытого глобального состояния и можно было работать с
несколькими равноправными экранами одновременно.

Сейчас это компонент ESP-IDF с драйверами большинства распространённых
контроллеров панелей, от маленьких OLED на I2C до панелей MIPI-DSI на ESP32-P4.
С каждой панелью программа работает одинаково, на какой бы шине та ни была:
SPI, QSPI, I2C, 8-битной параллельной, параллельной RGB или MIPI-DSI;
виртуальный экран в памяти — ещё один дисплей, такой же, как остальные.
На DGX построены [DGX-UI](https://components.espressif.com/components/jef-sure/dgx-ui) (элементы интерфейса),
[DGX-DI](https://components.espressif.com/components/jef-sure/dgx-di) (сенсорный ввод),
[DGX-GE](https://components.espressif.com/components/jef-sure/dgx-ge) (игровой движок) и
[DGX-LVGL](https://components.espressif.com/components/jef-sure/dgx-lvgl) (LVGL поверх DGX).

Часть программы можно писать на Tcl. В DGX есть диалект Tcl 8.6: скрипты
компилируются в байт-код при сборке прошивки, поэтому опечатка в имени
команды останавливает сборку, и выполняются из flash рядом с кодом программы
на C. Они рисуют командами `dgx`, управляют GPIO, вызывают команды, которые
программа пишет на C, и встают на паузу, не останавливая задачу, в которой
работают; консоль на последовательном порту выполняет Tcl, набранный прямо на
чипе. Дисплей для этого не нужен:
[tcl_hello](https://github.com/jef-sure/esp32-component-dgx/tree/main/examples/tcl_hello)
только мигает светодиодом платы и отвечает на её кнопку. Периферию и сеть,
от I²C и звука до Wi-Fi, HTTP, MQTT и BLE, скриптам даёт компонент
[DGX Tcl Extra](https://components.espressif.com/components/jef-sure/dgx-tcl-extra). С DGX-UI целая страница виджетов — скрипт на Tcl с командами в стиле Tk:
`column`, `row`, `label`, `button`, `scale`, `checkbutton`. Подробнее в
разделе [Скрипты на Tcl](#скрипты-на-tcl).

Помимо обычных примитивов рисования:

- текст со сглаженными краями;
- точки, которые перетекают из одного глифа в другой, и рукописный текст,
  который пишется штрих за штрихом;
- фигуры с координатами между пикселями, в шестнадцатых долях пикселя, так что
  медленное движение идёт плавно: кольца, дуги, стрелки, эллипсы,
  прямоугольники со скруглёнными углами, многоугольники и линии через точки,
  залитые цветом или градиентом, с жёсткими или мягкими краями;
- текстуры на любом выпуклом четырёхугольнике, углы которого тоже лежат между
  пикселями: повёрнутые, растянутые, наклонённые или в перспективе, с
  билинейным смешиванием текселей и своей прозрачностью у каждого текселя;
- палитры, плавная смена картинок и полупрозрачный слой поверх картинки, даже
  на дисплеях, которые не читаются;
- шрифты из файлов TTF и OTF и картинки из PNG, JPEG, GIF и SVG, которые
  объявляются в CMake и делаются под плату при сборке, с размерами в пунктах
  или миллиметрах под её дисплей;
- картинки, шрифты, тексты и скрипты в пакете файлов (romfs) — разделе flash,
  который читается на месте и записывается без программы;
- свой декодер JPEG для картинок, которые хранятся в JPEG: он работает на
  обоих процессорах там, где их два, а на ESP32-S3 ещё и векторными командами
  и рисует фотографию 320x240 за 10,2 мс, где esp_new_jpeg тратит 17,3; на
  ESP32-P4 раскодирует аппаратный декодер чипа;
- графики значений с осями: линии, плавные кривые и столбцы на шкалах с
  круглым шагом, найденным по значениям, графики, которые принимают новые
  значения и рисуют только то, что они меняют, круговые диаграммы и кольца;
- QR-коды из текста, наибольшие для заданного прямоугольника;
- панели MIPI-DSI на ESP32-P4 без разрывов, а картинка, нарисованная
  маленькой, показывается на большом дисплее увеличенной и сглаженной;
- окно на компьютере, которое изображает дисплей и считает, сколько времени
  заняла бы его шина.

Движущуюся картинку DGX рисует в памяти и отправляет целиком, поэтому ничего
не мерцает. Рисование прямо на дисплей по SPI не ускорено отдельно, как в
LovyanGFX: один и тот же код работает на всех шинах и чипах. На дисплеях QSPI
и MIPI-DSI DGX быстрее LovyanGFX, на QSPI вдвое, по тесту PDQ на одних и тех
же платах: см. [Насколько быстро](#насколько-быстро).

Все картинки этого README нарисованы кодом самой DGX, запущенным на
компьютере.

## Содержание

- [С чего начать](#с-чего-начать)
- [Минимальный пример](#минимальный-пример)
- [Рецепты](#рецепты)
  - [Анимация без мерцания](#анимация-без-мерцания)
  - [Текст своим шрифтом](#текст-своим-шрифтом)
  - [Циферблат со стрелкой](#циферблат-со-стрелкой)
  - [Скрипты на Tcl](#скрипты-на-tcl)
  - [Ещё рецепты](#ещё-рецепты)
- [Примеры](#примеры)
- [Компоненты, которые работают с DGX](#компоненты-которые-работают-с-dgx)
- [Проекты на DGX](#проекты-на-dgx)
- [Насколько быстро](#насколько-быстро)
  - [Tcl рядом с Lua](#tcl-рядом-с-lua)
  - [Tcl рядом с MicroPython](#tcl-рядом-с-micropython)
- [Что входит в библиотеку](#что-входит-в-библиотеку)
- [Чипы](#чипы)
- [Документация](#документация)
- [Лицензия](#лицензия)

## С чего начать

Впервые с ESP32 и ESP-IDF? [Первые шаги](https://github.com/jef-sure/esp32-component-dgx/blob/main/docs/first-steps-ru.md)
ведут с нуля до своих программ за пять небольших шагов, каждый сначала в
окне на компьютере, потом на плате.

DGX — компонент ESP-IDF, опубликованный в
[ESP Component Registry](https://components.espressif.com/components/jef-sure/dgx)
как `jef-sure/dgx`. Его запускали на платах с ESP32, ESP32-C3, ESP32-S3 и
ESP32-P4, а написан он так, чтобы работать на любом чипе ESP32 из ESP-IDF;
шина появляется в `menuconfig` только на том чипе, у которого она есть.
Какая шина на каком чипе — в разделе [Чипы](#чипы).
Добавить в проект:

```sh
idf.py add-dependency "jef-sure/dgx^0.13.9"
```

или вписать в `main/idf_component.yml` самому:

```yaml
dependencies:
  jef-sure/dgx: "^0.13.9"
```

Затем включите нужные драйверы в `menuconfig`, в меню **DGX**. Драйвер
предлагается только после того, как включена шина, на которой он работает,
поэтому включайте обе; в `sdkconfig.defaults` опция драйвера без его шины
молча отбрасывается, и потом не проходит компоновка. Виртуальным экранам, в
которые рисует большинство рецептов ниже, нужна `CONFIG_DGX_ENABLE_VSCREEN`.
Чтобы работать над самой DGX, возьмите вместо этого репозиторий в
`components/`; хорошо подходит подмодуль git в `components/dgx`.

Чтобы начать с программы, которая уже работает, сделайте новый проект из
одного из [примеров](https://github.com/jef-sure/esp32-component-dgx/tree/main/examples):

```sh
compote project create-from-example -p my_project jef-sure/dgx:hw_morph_demo
```

Проект берёт DGX из реестра, и опции DGX уже записаны в его
`sdkconfig.defaults`. В README каждого примера названа плата, для которой он
написан, чаще всего CYD (ESP32-2432S028R), и её выводы.

## Минимальный пример

Полная настройка панели ST7789 на SPI:

```c
#include "bus/dgx_spi_esp32.h"
#include "drivers/st7789.h"
#include "dgx_bits.h"
#include "dgx_colors.h"
#include "dgx_draw.h"
#include "dgx_font.h"
#include "fonts/LiberationSansRegular12.h"

// 1. create a bus
dgx_bus_protocols_t *bus =
  dgx_spi_init(SPI3_HOST, SPI_DMA_CH_AUTO,
               GPIO_NUM_23, GPIO_NUM_19,
               GPIO_NUM_18, GPIO_NUM_5,
               GPIO_NUM_27, 40 * 1000 * 1000);

// 2. create a screen on top of that bus
dgx_screen_t *scr = dgx_st7789_init(bus, GPIO_NUM_33, GPIO_NUM_NC, 16, DgxScreenRGB, DGX_ST7789_240X320);

// 3. draw something
dgx_fill_rectangle(scr, 0, 0, scr->width, scr->height,
                   DGX_BLACK(dgx_rgb_to_16));
const dgx_font_context_t text = {.scr = scr, .font = &LiberationSansRegular12,
                                 .color = DGX_WHITE(dgx_rgb_to_16)};
dgx_font_draw(&text, 10, 18, "Hello world");
```

[examples/screen_demo](https://github.com/jef-sure/esp32-component-dgx/tree/main/examples/screen_demo) — та же программа целиком,
для ILI9341 на обычных выводах ESP32.

## Рецепты

Короткие ответы на то, что ищут в первую очередь: четыре здесь, остальные —
[по темам](#ещё-рецепты). Почти каждый рецепт называет полный пример, который
можно запустить и прочитать; функции перечислены в [справочнике
API](https://github.com/jef-sure/esp32-component-dgx/blob/main/docs/api-ru.md#справочник-api).

### Анимация без мерцания

Каждый кадр рисуется в виртуальный экран в ОЗУ, а готовый кадр уходит на
панель за один раз.

```c
#include "dgx_vscreen.h"

dgx_screen_t *frame = dgx_vscreen_init(scr->width, scr->height, 16, DgxScreenRGB);

for (int x = 0; x < scr->width; ++x) {
    dgx_fill_rectangle(frame, 0, 0, frame->width, frame->height, DGX_BLACK(dgx_rgb_to_16));
    dgx_fill_circle(frame, x, frame->height / 2, 12, DGX_CYAN(dgx_rgb_to_16));
    dgx_vscreen_to_screen(scr, 0, 0, frame, 0);
}
```

Чтобы отправлять только то, что изменилось, держите на виртуальном экране
открытый пакет и спрашивайте у него изменённый прямоугольник. Пакет
открывается один раз, до того как что-либо нарисовано, и остаётся открытым.
Любой пакет, который закрывается на глубине 0, в том числе тот, что функция
рисования открывает для себя сама, передаёт изменения в `update_screen()`
виртуального экрана, а та ничего не делает, и изменения теряются.

```c
dgx_screen_batch_begin(frame);          // once, before anything is drawn, and left open

draw_something(frame);
int left, top, width, height;
if (dgx_screen_take_dirty(frame, &left, &top, &width, &height)) {
    dgx_vscreen_region_to_screen(scr, left, top, frame, left, top, width, height, 0);
}
```

Пример: [examples/hw_soft_pen_demo](https://github.com/jef-sure/esp32-component-dgx/tree/main/examples/hw_soft_pen_demo). Другие вызовы:
[Виртуальные экраны](https://github.com/jef-sure/esp32-component-dgx/blob/main/docs/api-ru.md#виртуальные-экраны-api).

### Текст своим шрифтом

В DGX есть несколько шрифтов, в `src/fonts/`:

<picture>
  <source media="(prefers-color-scheme: dark)" srcset="https://raw.githubusercontent.com/jef-sure/esp32-component-dgx/main/docs/images/fonts-dark.png">
  <img src="https://raw.githubusercontent.com/jef-sure/esp32-component-dgx/main/docs/images/fonts-light.png" width="700" alt="Четырнадцать шрифтов из комплекта, каждый показан самим собой рядом со своим именем: растровые шрифты, светящиеся точечные шрифты, погодные символы, рукописный шрифт">
</picture>

Если их мало, `font2c` превращает шрифт TTF или BDF в пару исходников C,
`.c` и `.h`. Ему дают размер в пикселях и нужные диапазоны Unicode:

```sh
cc font2c/font2c.c -o font2c/font2c $(pkg-config --cflags --libs freetype2)
./font2c/font2c path/to/YourFont.ttf 16 0x20 0x7e 0x410 0x44f
```

Файл `.c` перенесите в `src/fonts/`, а `.h` — в `include/fonts/`, и
пользуйтесь шрифтом как встроенным; следующая сборка сама подхватит новый
файл:

```c
#include "fonts/YourFontRegular16.h"

const dgx_font_context_t text = {.scr = scr, .font = &YourFontRegular16, .color = color};
dgx_font_draw(&text, 10, 30, "Привет");
```

Подробно: [font2c/README.md](https://github.com/jef-sure/esp32-component-dgx/blob/main/font2c/README.md).

Глиф, который на панели вышел плохо, исправляется руками в редакторе
шрифтов, [font-editor/index.html](https://github.com/jef-sure/esp32-component-dgx/blob/main/font-editor/README.md): откройте `.c`,
перерисуйте глиф и сохраните патч, `YourFontRegular16.patch.json`. Затем
сделайте шрифт заново с ним, `./font2c/font2c -p YourFontRegular16.patch.json
path/to/YourFont.ttf 16 ...`; шрифт, сделанный при сборке, находит свой
патч сам, см. «Глифы, исправленные руками» в
[docs/fonts-ru.md](https://github.com/jef-sure/esp32-component-dgx/blob/main/docs/fonts-ru.md#глифы-исправленные-руками).

### Циферблат со стрелкой

Кольцо с круглыми концами и градиентом для значения, а риски и стрелка —
клинья, то есть линии, ширина которых меняется от одного конца к другому.
Положения и размеры задаются в шестнадцатых долях пикселя, так что стрелка
сдвигается за кадр меньше чем на пиксель и не прыгает.

```c
#define S(v) ((int)lroundf((v) * DGX_SUBPIXEL))
const float x = cx + 0.5f, y = cy + 0.5f;                 // the centre of the pixel (cx, cy)
const float at = 225.0f - 270.0f * value / 100;           // degrees, counter-clockwise, 90 up

dgx_ring_t ring = {.x = S(x), .y = S(y), .r_inner = S(81), .r_outer = S(95), .from = -45, .to = 225, .round = true,
                   .paint = {.color = dim, .flags = DGX_PAINT_SOFT}};
dgx_fill_ring_with(scr, &ring);                            // the track
ring.from  = at;                                           // the value, green to red from left to right
ring.paint = (dgx_paint_t){.color = green, .color2 = red, .gx = {S(x - 95), S(x + 95)}, .gy = {S(y), S(y)},
                           .flags = DGX_PAINT_SOFT | DGX_PAINT_LINEAR};
dgx_fill_ring_with(scr, &ring);

const float a = at * (float)M_PI / 180;
dgx_wedge_t needle = {.x = {S(x), S(x + 74 * cosf(a))}, .y = {S(y), S(y - 74 * sinf(a))},
                      .width = {S(9), S(1.6f)}, .round = true, .paint = {.color = red, .flags = DGX_PAINT_SOFT}};
dgx_draw_wedge_with(scr, &needle);
dgx_ellipse_t hub = {.x = S(x), .y = S(y), .rx = S(7.5f), .ry = S(7.5f), .paint = {.color = white, .flags = DGX_PAINT_SOFT}};
dgx_fill_ellipse_with(scr, &hub);
```

Мягкие края смешиваются с тем, что уже есть на экране, поэтому циферблат
рисуют на экране, который можно прочитать: в виртуальный экран или на
дисплей, который хранится в памяти, как CO5300 и дисплей DSI. На дисплее
за шиной задайте `DGX_PAINT_PAPER` и цвет под циферблатом в `paper`.
Правила:
[Фигуры между пикселями](https://github.com/jef-sure/esp32-component-dgx/blob/main/docs/api-ru.md#фигуры-между-пикселями).
Пример: [examples/soft_shapes_demo](https://github.com/jef-sure/esp32-component-dgx/tree/main/examples/soft_shapes_demo), сцена DIAL, рядом с тем же
циферблатом, нарисованным вызовами в целых пикселях.

### Скрипты на Tcl

В DGX есть интерпретатор диалекта Tcl 8.6, его включает
`CONFIG_DGX_ENABLE_TCL=y`. Скрипт компилируется в байт-код при сборке
прошивки: опечатка в имени команды или неверное число аргументов
останавливает сборку с указанием файла и строки, а модуль выполняется прямо
из flash. Своей задачи у интерпретатора нет. Он работает в цикле программы,
и `after 900` ставит на паузу только тот скрипт, который его вызвал, а задача
тем временем рисует.

```cmake
idf_component_register(SRCS "main.c")
dgx_tcl_need(blink.tcl)
```

```tcl
# красный светодиод CYD горит, пока на GPIO 4 низкий уровень
gpio set 4 1
gpio mode 4 output
while {1} {
    gpio set 4 0; after 100
    gpio set 4 1; after 900
}
```

Часть на C — десяток строк в `app_main()`: память интерпретатора, модуль,
цикл. См. [Что делает main.c](https://github.com/jef-sure/esp32-component-dgx/blob/main/docs/tcl-start-ru.md#что-делает-mainc).

Скрипт рисует на экранах, которые ему даёт программа. Программа называет
дисплей и шрифты вызовом `dgx_tcl_ref_add()` до запуска скрипта, см.
[Набор dgx](https://github.com/jef-sure/esp32-component-dgx/blob/main/docs/tcl-c-api-ru.md#набор-dgx).
Рисует он командами `dgx`:

```tcl
dgx fill &screen 0x0a1430
dgx text draw &screen 10 30 "Tcl draws on DGX" -font &title -color 0xffc828 -bg 0x0a1430
dgx circle &screen 122 90 20 0x48c060 -fill

# шкала рисуется в своей памяти и уходит на дисплей целиком, чтобы её мягкие края смешались с фоном
set gauge [dgx vscreen new 56 56]
proc gauge {value} {
    global gauge
    set to [expr {225 - 2.7 * $value}]
    dgx fill $gauge 0x0a1430
    dgx ring $gauge 28 28 21 25 0x303848 -from 225 -to -45 -round -soft
    dgx ring $gauge 28 28 21 25 0x40c0ff -from 225 -to $to -round -soft
    dgx vscreen copy $gauge &screen 256 8
}
gauge 60
```

Пример: [examples/tcl_draw](https://github.com/jef-sure/esp32-component-dgx/tree/main/examples/tcl_draw).

DGX-UI строит на этом Tcl страницы виджетов командами в стиле Tk. Строка термостата:
надпись и переключатель, связанный с переменной `heat`:

```tcl
set heat 1
row -gap 4 -height 40 {
    label .state -style text -text Heating -rest -stretch
    label -text Heat -width 44 -stretch
    checkbutton -variable heat -width 72 -height 40
}
```

Скрипт выполняется в цикле DGX-UI, который рисует страницу и принимает
касания; часть такой программы на C — один вызов. Подробнее в
[Страницах на Tcl](https://github.com/jef-sure/esp32-component-dgx-ui/blob/main/docs/ru/tk.md) и в примере
[tcl_hello](https://github.com/jef-sure/esp32-component-dgx-ui/tree/main/examples/tcl_hello) из DGX-UI.

Команды программы на C описываются в файле описаний, и сборка сверяет с ним
каждый вызов в скриптах. В прошивке остаются только те команды, которые
зовут её скрипты: на ESP32 Tcl добавляет 129 КБ flash к прошивке, которая
выполняет скрипт (ESP-IDF 6.1, `-Os`), а размеры на других чипах и со всеми
командами — в разделе
[Размер](https://github.com/jef-sure/esp32-component-dgx/blob/main/docs/tcl-c-api-ru.md#размер).
С `CONFIG_DGX_TCL_COMPILER=y` плата компилирует и текст, так
что консоль на последовательном порту выполняет то, что в ней набрано. Как
начать, основы по урокам, полное руководство и C API — в
[Скриптах Tcl](https://github.com/jef-sure/esp32-component-dgx/blob/main/docs/tcl-ru.md).
Всё, чего из Tcl 8.6 в диалекте нет, перечислено с причинами в разделе
[Чего нет](https://github.com/jef-sure/esp32-component-dgx/blob/main/docs/tcl-reference-ru.md#чего-нет),
а все прочие различия — в разделе
[Отличия от Tcl 8.6](https://github.com/jef-sure/esp32-component-dgx/blob/main/docs/tcl-reference-ru.md#отличия-от-tcl-86).

Периферию и сетевые протоколы скриптам даёт компонент
[DGX Tcl Extra](https://components.espressif.com/components/jef-sure/dgx-tcl-extra) ([исходники](https://github.com/jef-sure/esp32-component-dgx-tcl-extra)) —
командами и классами TclOO. Команда, которая ждёт шину или сеть, ставит на
паузу только вызвавший её скрипт: ожидание идёт в задачах компонента, а
задача интерпретатора тем временем занимается экраном и другими скриптами.

```tcl
i2c_bus create bus0 -sda 21 -scl 22
i2c_device create sensor -bus bus0 -address 0x44
sensor write [binary format H* 2400]
set bytes [sensor read 6]
```

Что он даёт скриптам:

- чип и память: `esp info`, настройки в NVS, буферы во внутренней памяти или
  в PSRAM;
- периферию: АЦП, ШИМ и сервопривод, I²C, SPI, UART, RS-485 и Modbus RTU,
  адресные светодиоды, сенсорные входы, счётчик импульсов, RMT, MCPWM, TWAI
  (CAN), вывод звука через I²S или ШИМ и приём через I²S, клавиатуру USB HID;
- сеть: Wi-Fi в режиме станции, HTTP-сервер с WebSocket, mDNS, команду
  `clock` с SNTP, клиент HTTP и HTTPS, MQTT, сокеты TCP и UDP, клиент
  WebSocket, Modbus TCP;
- Bluetooth LE: сервер и клиент GATT.

Сведения о чипе, NVS, буферы, АЦП, ШИМ, I²C, SPI и UART собираются всегда,
остальные наборы включаются в `menuconfig`, а из собранных `dgx_tcl_init()`
добавляет только те, что вызывают скрипты. Уроки для ESP32-S3 идут от
RGB-светодиода до веб-страницы, часов по NTP и BLE:
[examples/s3_tutorial](https://github.com/jef-sure/esp32-component-dgx-tcl-extra/blob/main/examples/s3_tutorial/README-ru.md).

### Ещё рецепты

**[Текст и шрифты](https://github.com/jef-sure/esp32-component-dgx/blob/main/docs/cookbook-text-ru.md)**

<picture>
  <source media="(prefers-color-scheme: dark)" srcset="https://raw.githubusercontent.com/jef-sure/esp32-component-dgx/main/docs/images/soft-text-dark.png">
  <img src="https://raw.githubusercontent.com/jef-sure/esp32-component-dgx/main/docs/images/soft-text-light.png" width="500" alt="DejaVu Sans 16 px в один бит и в 4 бита на пиксель, в натуральную величину и вчетверо крупнее">
</picture>

- <a id="шрифты-сделанные-при-сборке"></a>[Шрифты, сделанные при сборке](https://github.com/jef-sure/esp32-component-dgx/blob/main/docs/cookbook-text-ru.md#шрифты-сделанные-при-сборке): файлы TTF и OTF объявляются в CMake и превращаются в шрифты нужного размера с нужными программе буквами.
- <a id="текст-с-мягкими-краями"></a>[Текст с мягкими краями](https://github.com/jef-sure/esp32-component-dgx/blob/main/docs/cookbook-text-ru.md#текст-с-мягкими-краями): сглаженные шрифты в 2 и 4 бита на пиксель и числа, которые меняются без мигания.
- <a id="прокрутка-текста"></a>[Прокрутка текста](https://github.com/jef-sure/esp32-component-dgx/blob/main/docs/cookbook-text-ru.md#прокрутка-текста): терминал, бегущая строка, аппаратная прокрутка ILI9341.

**[Индикаторы, графики и фигуры](https://github.com/jef-sure/esp32-component-dgx/blob/main/docs/cookbook-figures-ru.md)**

<picture>
  <source media="(prefers-color-scheme: dark)" srcset="https://raw.githubusercontent.com/jef-sure/esp32-component-dgx/main/docs/images/chart-dark.png">
  <img src="https://raw.githubusercontent.com/jef-sure/esp32-component-dgx/main/docs/images/chart-light.png" width="700" alt="График суток: температура плавной кривой над закрашенной областью, осадки столбцами на своей шкале, три оси; кольцо из долей">
</picture>

- <a id="кольцевой-индикатор"></a>[Кольцевой индикатор](https://github.com/jef-sure/esp32-component-dgx/blob/main/docs/cookbook-figures-ru.md#кольцевой-индикатор): кольцо, которое заполняется по значению и перерисовывает только то, что изменилось.
- <a id="круговая-диаграмма-дуги-значок-wi-fi"></a>[Круговая диаграмма, дуги, значок Wi-Fi](https://github.com/jef-sure/esp32-component-dgx/blob/main/docs/cookbook-figures-ru.md#круговая-диаграмма-дуги-значок-wi-fi): секторы и дуги по углам.
- <a id="график"></a>[График](https://github.com/jef-sure/esp32-component-dgx/blob/main/docs/cookbook-figures-ru.md#график): линия любой толщины через список показаний, ломаная или гладкая.
- <a id="график-с-осями"></a>[График с осями](https://github.com/jef-sure/esp32-component-dgx/blob/main/docs/cookbook-figures-ru.md#график-с-осями): линии, кривые, столбцы и круговые диаграммы по своим массивам, с сеткой, осями и подписями, в том числе по мере поступления значений.
- <a id="qr-код"></a>[QR-код](https://github.com/jef-sure/esp32-component-dgx/blob/main/docs/cookbook-figures-ru.md#qr-код): адрес или сеть Wi-Fi для камеры телефона.
- <a id="круг-с-мягким-краем"></a>[Круг с мягким краем](https://github.com/jef-sure/esp32-component-dgx/blob/main/docs/cookbook-figures-ru.md#круг-с-мягким-краем): закрашенный круг с мягким краем пера.
- <a id="фигуры-с-градиентами-полупрозрачные-между-пикселями"></a>[Фигуры с градиентами, полупрозрачные, между пикселями](https://github.com/jef-sure/esp32-component-dgx/blob/main/docs/cookbook-figures-ru.md#фигуры-с-градиентами-полупрозрачные-между-пикселями): кольца, клинья, эллипсы, скруглённые прямоугольники, многоугольники и линии с точностью до шестнадцатой доли пикселя.

**[Картинки и спрайты](https://github.com/jef-sure/esp32-component-dgx/blob/main/docs/cookbook-pictures-ru.md)**

<picture>
  <source media="(prefers-color-scheme: dark)" srcset="https://raw.githubusercontent.com/jef-sure/esp32-component-dgx/main/docs/images/pixel-scale-dark.png">
  <img src="https://raw.githubusercontent.com/jef-sure/esp32-component-dgx/main/docs/images/pixel-scale-light.png" width="640" alt="Маленькая картинка втрое крупнее: квадратами, Scale3x и Scale3xSFX">
</picture>

- <a id="картинка-любого-размера-под-любым-углом"></a>[Картинка любого размера под любым углом](https://github.com/jef-sure/esp32-component-dgx/blob/main/docs/cookbook-pictures-ru.md#картинка-любого-размера-под-любым-углом): картинка увеличенная, повёрнутая, зеркальная или в перспективе, по любым четырём углам.
- <a id="увеличенная-пиксельная-графика"></a>[Увеличенная пиксельная графика](https://github.com/jef-sure/esp32-component-dgx/blob/main/docs/cookbook-pictures-ru.md#увеличенная-пиксельная-графика): в 1,5, 2, 3 или 4 раза, квадратами или со сглаживанием Scale2x и Scale3x.
- <a id="спрайт-или-значок-из-flash"></a>[Спрайт или значок из flash](https://github.com/jef-sure/esp32-component-dgx/blob/main/docs/cookbook-pictures-ru.md#спрайт-или-значок-из-flash): картинки в 1, 4 и 8 бит, прозрачные, зеркальные, в других цветах.
- <a id="значок-или-логотип-прямо-на-дисплее"></a>[Значок или логотип прямо на дисплее](https://github.com/jef-sure/esp32-component-dgx/blob/main/docs/cookbook-pictures-ru.md#значок-или-логотип-прямо-на-дисплее): картинка в один цвет или в RGB565, без виртуального экрана.
- <a id="картинки-из-файлов-png"></a>[Картинки из файлов PNG](https://github.com/jef-sure/esp32-component-dgx/blob/main/docs/cookbook-pictures-ru.md#картинки-из-файлов-png): файлы PNG и SVG, которые при сборке программы становятся картинками для дисплея.
- <a id="картинка-jpeg"></a>[Картинка JPEG](https://github.com/jef-sure/esp32-component-dgx/blob/main/docs/cookbook-pictures-ru.md#картинка-jpeg): фотография раскодируется прямо на экран, даже если она больше памяти чипа.
- <a id="файлы-в-отдельном-разделе-flash-romfs"></a>[Файлы в отдельном разделе flash (romfs)](https://github.com/jef-sure/esp32-component-dgx/blob/main/docs/cookbook-pictures-ru.md#файлы-в-отдельном-разделе-flash-romfs): картинки, шрифты, тексты и скрипты прошиваются отдельно от программы и читаются на месте.

**[Палитры, переходы и прозрачность](https://github.com/jef-sure/esp32-component-dgx/blob/main/docs/cookbook-effects-ru.md)**

<picture>
  <source media="(prefers-color-scheme: dark)" srcset="https://raw.githubusercontent.com/jef-sure/esp32-component-dgx/main/docs/images/overlay-dark.png">
  <img src="https://raw.githubusercontent.com/jef-sure/esp32-component-dgx/main/docs/images/overlay-light.png" width="516" alt="Три кнопки с лёгкой тенью поверх картинки из плиток и колец: слой непрозрачный и весь слой при 150 из 255">
</picture>

- <a id="палитра-затухание-и-вспышка"></a>[Палитра, затухание и вспышка](https://github.com/jef-sure/esp32-component-dgx/blob/main/docs/cookbook-effects-ru.md#палитра-затухание-и-вспышка): таблица из 256 цветов меняет весь кадр, не перерисовывая ни одного пикселя.
- <a id="плавный-переход-между-двумя-картинками"></a>[Плавный переход между двумя картинками](https://github.com/jef-sure/esp32-component-dgx/blob/main/docs/cookbook-effects-ru.md#плавный-переход-между-двумя-картинками): одна картинка превращается в другую шагами прозрачности.
- <a id="мягкая-фигура-как-штамп"></a>[Мягкая фигура как штамп](https://github.com/jef-sure/esp32-component-dgx/blob/main/docs/cookbook-effects-ru.md#мягкая-фигура-как-штамп): фигура рисуется один раз и ложится на любую картинку в любом цвете, размере и прозрачности.
- <a id="полупрозрачные-кнопки-поверх-картинки"></a>[Полупрозрачные кнопки поверх картинки](https://github.com/jef-sure/esp32-component-dgx/blob/main/docs/cookbook-effects-ru.md#полупрозрачные-кнопки-поверх-картинки): один полупрозрачный слой поверх всего, что уходит на дисплей.

**[Рукописный текст и морфинг](https://github.com/jef-sure/esp32-component-dgx/blob/main/docs/cookbook-handwriting-ru.md)**

<picture>
  <source media="(prefers-color-scheme: dark)" srcset="https://raw.githubusercontent.com/jef-sure/esp32-component-dgx/main/docs/images/handwriting-dark.png">
  <img src="https://raw.githubusercontent.com/jef-sure/esp32-component-dgx/main/docs/images/handwriting-light.png" width="560" alt="Рукописная строка, готовая и написанная наполовину">
</picture>

- <a id="рукописный-текст"></a>[Рукописный текст](https://github.com/jef-sure/esp32-component-dgx/blob/main/docs/cookbook-handwriting-ru.md#рукописный-текст): текст, написанный штрихами, сразу или в темпе пера.
- <a id="морфинг-рукописного-текста"></a>[Морфинг рукописного текста](https://github.com/jef-sure/esp32-component-dgx/blob/main/docs/cookbook-handwriting-ru.md#морфинг-рукописного-текста): одно написанное слово превращается в другое.
- <a id="морфинг-одного-глифа-в-другой"></a>[Морфинг одного глифа в другой](https://github.com/jef-sure/esp32-component-dgx/blob/main/docs/cookbook-handwriting-ru.md#морфинг-одного-глифа-в-другой): точки одного символа перелетают на места другого.

**[Дисплеи](https://github.com/jef-sure/esp32-component-dgx/blob/main/docs/cookbook-displays-ru.md)**

- <a id="монохромный-oled"></a>[Монохромный OLED](https://github.com/jef-sure/esp32-component-dgx/blob/main/docs/cookbook-displays-ru.md#монохромный-oled): SSD1306, SSD1309, SH1106, ST7565R и ST7920, те же вызовы рисования.
- <a id="электронная-бумага-чёрный-белый-и-красный"></a>[Электронная бумага: чёрный, белый и красный](https://github.com/jef-sure/esp32-component-dgx/blob/main/docs/cookbook-displays-ru.md#электронная-бумага-чёрный-белый-и-красный): панель на SSD1680: нарисовать, обновить, картинка держится без питания.
- <a id="электронная-бумага-16-оттенков-серого"></a>[Электронная бумага: 16 оттенков серого](https://github.com/jef-sure/esp32-component-dgx/blob/main/docs/cookbook-displays-ru.md#электронная-бумага-16-оттенков-серого): панель M5Paper на IT8951: картинки в 16 оттенках и быстрые чёрно-белые изменения.
- <a id="дисплей-mipi-dsi-без-разрывов"></a>[Дисплей MIPI-DSI без разрывов](https://github.com/jef-sure/esp32-component-dgx/blob/main/docs/cookbook-displays-ru.md#дисплей-mipi-dsi-без-разрывов): два буфера кадра на ESP32-P4, вся картинка одним пакетом.
- <a id="поворот-экрана"></a>[Поворот экрана](https://github.com/jef-sure/esp32-component-dgx/blob/main/docs/cookbook-displays-ru.md#поворот-экрана): альбомная ориентация, вверх ногами, зеркально, одним вызовом.
- <a id="рисование-из-нескольких-задач"></a>[Рисование из нескольких задач](https://github.com/jef-sure/esp32-component-dgx/blob/main/docs/cookbook-displays-ru.md#рисование-из-нескольких-задач): дисплеем владеет одна задача, или каждый пакет защищает мьютекс.
- <a id="lvgl-поверх-dgx"></a>[LVGL поверх DGX](https://github.com/jef-sure/esp32-component-dgx/blob/main/docs/cookbook-displays-ru.md#lvgl-поверх-dgx): экран DGX как дисплей LVGL.

**Arduino и компьютер**

- <a id="скетч-arduino"></a>[Скетч Arduino](https://github.com/jef-sure/esp32-component-dgx/blob/main/docs/arduino-ru.md#скетч-arduino): вызовы Arduino и ESP-IDF в одном скетче, сборка в ESP-IDF или PlatformIO.
- <a id="эффект-на-компьютере"></a>[Эффект на компьютере](https://github.com/jef-sure/esp32-component-dgx/blob/main/docs/host-window-ru.md#эффект-на-компьютере): эффект в окне на компьютере, прежде чем он попадёт на плату.

## Примеры

Каждый пример — проект ESP-IDF со своим README. Каждый называет
`jef-sure/dgx` в `main/idf_component.yml` с `override_path` к репозиторию,
в котором лежит, так что, собранный из рабочей копии, он берёт эту DGX;
ESP-IDF 6 предупреждает, что имя не совпадает, если рабочая копия лежит не
в каталоге `dgx`. Копия примера в другом месте, без строки `override_path`,
берёт DGX из ESP Component Registry. Из рабочей копии:

```sh
cd examples/screen_demo
idf.py set-target esp32
idf.py flash monitor
```

| Пример | Плата | Что показывает |
| --- | --- | --- |
| [first_steps_1_hello](https://github.com/jef-sure/esp32-component-dgx/tree/main/examples/first_steps_1_hello) | CYD или любая плата boards | приветствие посередине экрана, своё имя и цвета; [Первые шаги](https://github.com/jef-sure/esp32-component-dgx/blob/main/docs/first-steps-ru.md) |
| [first_steps_2_text](https://github.com/jef-sure/esp32-component-dgx/tree/main/examples/first_steps_2_text) | CYD или любая плата boards | время с запуска и касания дисплея, меняются на месте; [Первые шаги](https://github.com/jef-sure/esp32-component-dgx/blob/main/docs/first-steps-ru.md) |
| [first_steps_3_shapes](https://github.com/jef-sure/esp32-component-dgx/tree/main/examples/first_steps_3_shapes) | CYD или любая плата boards | картинка из прямоугольников, кругов, треугольников и линий, цвета по именам; [Первые шаги](https://github.com/jef-sure/esp32-component-dgx/blob/main/docs/first-steps-ru.md) |
| [first_steps_4_motion](https://github.com/jef-sure/esp32-component-dgx/tree/main/examples/first_steps_4_motion) | CYD или любая плата boards | мячик отскакивает и летит туда, где коснулись, без мерцания; [Первые шаги](https://github.com/jef-sure/esp32-component-dgx/blob/main/docs/first-steps-ru.md) |
| [first_steps_5_pictures](https://github.com/jef-sure/esp32-component-dgx/tree/main/examples/first_steps_5_pictures) | CYD или любая плата boards | фото JPEG по размеру экрана, значок из PNG с мягкими краями; [Первые шаги](https://github.com/jef-sure/esp32-component-dgx/blob/main/docs/first-steps-ru.md) |
| [screen_demo](https://github.com/jef-sure/esp32-component-dgx/tree/main/examples/screen_demo) | ESP32 с ILI9341 | тест графики: заливки, текст, линии, прямоугольники, круги, треугольники |
| [arduino_demo](https://github.com/jef-sure/esp32-component-dgx/tree/main/examples/arduino_demo) | CYD | DGX в скетче Arduino: `setup()`, `loop()` и Arduino как компонент ESP-IDF |
| [fonts_demo](https://github.com/jef-sure/esp32-component-dgx/tree/main/examples/fonts_demo) | CYD | шрифты, сделанные при сборке: заголовок с размером в миллиметрах, абзац начертанием, подобранным по правилам, часы встроенным шрифтом |
| [soft_text_demo](https://github.com/jef-sure/esp32-component-dgx/tree/main/examples/soft_text_demo) | CYD | шрифты в 4 бита на пиксель рядом со шрифтами в один бит на светлой и тёмной бумаге, счётчик, рисуемый поверх себя, текст поверх картинки; время рисования строки |
| [dsi_demo](https://github.com/jef-sure/esp32-component-dgx/tree/main/examples/dsi_demo) | JC1060P470, JC8012P4A1C или VIEWE UEP4S070 (ESP32-P4, MIPI-DSI на 7 или 10,1 дюйма) | такой же тест для дисплея DSI, режимы обновления, ровная частота кадров, замер платы с сохранением чисел |
| [figures_scroll_demo](https://github.com/jef-sure/esp32-component-dgx/tree/main/examples/figures_scroll_demo) | CYD или JC1060P470 | круговая диаграмма, дуги, значок Wi-Fi, прокрутка терминала и графика; печатает время |
| [chart_demo](https://github.com/jef-sure/esp32-component-dgx/tree/main/examples/chart_demo) | CYD | погода за сутки с тремя осями, график, значения которого сдвигаются влево, развёртка прямо на дисплее, круговая диаграмма и кольцо; у каждого время |
| [graphicstest](https://github.com/jef-sure/esp32-component-dgx/tree/main/examples/graphicstest) | CYD, JC4827W543 или JC1060P470 | тест графики PDQ из Adafruit_GFX, TFT_eSPI и LovyanGFX, сделанный на DGX, его таблица в журнале и на экране; см. [Насколько быстро](#насколько-быстро) |
| [texture_demo](https://github.com/jef-sure/esp32-component-dgx/tree/main/examples/texture_demo) | CYD | карточка с текстурой: масштаб, поворот, покачивание |
| [soft_shapes_demo](https://github.com/jef-sure/esp32-component-dgx/tree/main/examples/soft_shapes_demo) | Waveshare ESP32-S3-Touch-AMOLED-1.32 (CO5300, круглый 466x466) | циферблат, фигуры, график, карточка с текстурой и кольцевой индикатор, каждый нарисован в целых пикселях с жёсткими краями рядом с тем же, поставленным между пикселями с мягкими краями; градиенты, полупрозрачная заливка, карта прозрачности; время каждого |
| [sprite_palette_demo](https://github.com/jef-sure/esp32-component-dgx/tree/main/examples/sprite_palette_demo) | CYD | спрайты в 1, 4 и 8 бит в разных картах цветов, отражённые, повёрнутые и обрезанные; день, ночь, молния и затухание одной только таблицей цветов |
| [gif_demo](https://github.com/jef-sure/esp32-component-dgx/tree/main/examples/gif_demo) | CYD | три анимации GIF, превращённые при сборке в файлы картинок, каждый кадр рисуется в свой срок: индикатор ожидания, прыгающий мяч, полоса, проигранная трижды; работает и на компьютере, через `make run` |
| [jpeg_demo](https://github.com/jef-sure/esp32-component-dgx/tree/main/examples/jpeg_demo) | CYD | картинки JPEG из flash и с чтением по частям: большая, уменьшенная; движущаяся под экраном, у которой декодируется только видимая часть; увеличенная и повёрнутая; время каждой; работает и на компьютере, через `make run` |
| [pixel_scale_demo](https://github.com/jef-sure/esp32-component-dgx/tree/main/examples/pixel_scale_demo) | CYD, JC1060P470 или JC8012P4A1C | маленькая картинка, увеличенная в два, три и четыре раза квадратами, Scale2x и Scale3x, Scale2xSFX и Scale3xSFX, со временем каждого способа |
| [alpha_demo](https://github.com/jef-sure/esp32-component-dgx/tree/main/examples/alpha_demo) | CYD, JC1060P470 или JC8012P4A1C | две картинки, плавно переходящие одна в другую, мягкая фигура, много раз поставленная маской поверх картинки, полупрозрачный слой кнопок с лёгкой тенью поверх прокручивающейся картинки; время каждого |
| [flip_clock_demo](https://github.com/jef-sure/esp32-component-dgx/tree/main/examples/flip_clock_demo) | CYD | перекидные часы со временем из сети через board-setup; карточки переворачиваются четырёхугольниками с текстурой |
| [morph_demo](https://github.com/jef-sure/esp32-component-dgx/tree/main/examples/morph_demo) | CYD | слова, перетекающие буква за буквой; работает и на компьютере, через `make run` или для цели linux в ESP-IDF ([Эффект на компьютере](#эффект-на-компьютере)) |
| [glyph_morph_demo](https://github.com/jef-sure/esp32-component-dgx/tree/main/examples/glyph_morph_demo) | CYD | один большой символ, перетекающий в следующий |
| [weather_morph_demo](https://github.com/jef-sure/esp32-component-dgx/tree/main/examples/weather_morph_demo) | CYD | погодные символы часов, перетекающие друг в друга в том порядке, в каком меняется погода |
| [life_morph_demo](https://github.com/jef-sure/esp32-component-dgx/tree/main/examples/life_morph_demo) | CYD | игра «Жизнь» Конвея с перетекающими поколениями |
| [hw_font_demo](https://github.com/jef-sure/esp32-component-dgx/tree/main/examples/hw_font_demo) | CYD | текст, написанный от руки, штрих за штрихом |
| [hw_morph_demo](https://github.com/jef-sure/esp32-component-dgx/tree/main/examples/hw_morph_demo) | CYD | рукописные слова, перетекающие одно в другое |
| [hw_soft_pen_demo](https://github.com/jef-sure/esp32-component-dgx/tree/main/examples/hw_soft_pen_demo) | CYD или JC1060P470 | письмо мягким пером, строки, которые сдвигаются, освобождая место |
| [tcl_hello](https://github.com/jef-sure/esp32-component-dgx/tree/main/examples/tcl_hello) | CYD | скрипт на Tcl мигает светодиодом платы и отвечает на её кнопку |
| [tcl_draw](https://github.com/jef-sure/esp32-component-dgx/tree/main/examples/tcl_draw) | CYD | скрипт на Tcl рисует на дисплее командами `dgx` |
| [tcl_console](https://github.com/jef-sure/esp32-component-dgx/tree/main/examples/tcl_console) | CYD | Tcl, набранный в последовательном порту, компилируется на плате, пока идут запущенные им скрипты |
| [tcl_chart](https://github.com/jef-sure/esp32-component-dgx/tree/main/examples/tcl_chart) | CYD | скрипт на Tcl строит график температуры и влажности, добавляет по значению в секунду, рисует оси и кольцо |
| [tcl_flip_clock](https://github.com/jef-sure/esp32-component-dgx/tree/main/examples/tcl_flip_clock) | CYD | перекидные часы на Tcl: карточки, падающие листки, дата и кнопка в скрипте; Wi-Fi настраивается из браузера телефона |
| [romfs_demo](https://github.com/jef-sure/esp32-component-dgx/tree/main/examples/romfs_demo) | CYD | значок, шрифт, текст и скрипт на Tcl в пакете отдельного раздела flash; `idf.py res-flash` обновляет их без программы |
| [tcl_panel](https://github.com/jef-sure/esp32-component-dgx/tree/main/examples/tcl_panel) | CYD | прошивка из двух частей: программа со всеми командами Tcl, которую записывают один раз, и пакет со скриптом и всем, что он показывает; пакет заменяют с карты SD или по кабелю; есть и набор, который собирает такие пакеты без ESP-IDF |
| [st7796s_demo](https://github.com/jef-sure/esp32-component-dgx/tree/main/examples/st7796s_demo) | ESP32 с модулем ST7796S 320x480 на SPI | проверка модуля: именованные цвета и градиенты в 16 и 18 бит на пиксель, восемь положений экрана на панели, время заливки |
| [nv3007_demo](https://github.com/jef-sure/esp32-component-dgx/tree/main/examples/nv3007_demo) | ESP32-C3 с полоской NV3007 2,79" 142x428 на SPI | проверка модуля: именованные цвета и градиенты, восемь положений экрана на панели, время заливки, линии толщиной в один пиксель |
| [ssd1322_demo](https://github.com/jef-sure/esp32-component-dgx/tree/main/examples/ssd1322_demo) | ESP32 с OLED SSD1322 3,12" на 8-битной параллельной шине | 16 оттенков серого, текст двумя шрифтами, линии и круги, серый градиент |
| [ssd1680_demo](https://github.com/jef-sure/esp32-component-dgx/tree/main/examples/ssd1680_demo) | ESP32 с модулем электронной бумаги WeAct Studio 2,9" в чёрном, белом и красном | текст, три цвета и фигуры в альбомной ориентации, восемь положений экрана на панели; время обновления в журнале |
| [it8951_demo](https://github.com/jef-sure/esp32-component-dgx/tree/main/examples/it8951_demo) | M5Paper: ESP32 с панелью электронной бумаги 960x540, 16 оттенков серого | оттенки, мягкие края, пять режимов обновления, быстрый счётчик, восемь положений экрана; время обновлений в журнале |

CYD (Cheap Yellow Display) — это ESP32-2432S028R: ESP32 с ILI9341 320x240 на
SPI.

## Компоненты, которые работают с DGX

Каждый из них есть в ESP Component Registry и добавляет к DGX то, что нужно
программе вокруг дисплея:

- [jef-sure/dgx-ui](https://components.espressif.com/components/jef-sure/dgx-ui) ([исходники](https://github.com/jef-sure/esp32-component-dgx-ui)): библиотека
  виджетов: кнопки, ползунки, списки, поля ввода, картинки, всплывающие окна и
  страницы в строках и столбцах, которыми управляют пальцем, кнопками или
  ручкой; значения, которые приходят сообщениями из других задач, анимация
  только пока виджет просит времени. Страницу можно написать на Tcl командами
  в стиле Tk, и она компилируется при сборке прошивки, как любой скрипт DGX:
  [Страницы на Tcl](https://github.com/jef-sure/esp32-component-dgx-ui/blob/main/docs/ru/tk.md).
- [jef-sure/dgx-di](https://components.espressif.com/components/jef-sure/dgx-di) ([исходники](https://github.com/jef-sure/esp32-component-dgx-di)): сенсорный ввод.
  Пальцы на сенсорной панели становятся пальцами на дисплее и поворачиваются
  вместе с экраном; калибровка, измеренная на плате, жесты в миллиметрах,
  кнопки, которые рисует программа, полупрозрачный геймпад и клавиатура на
  дисплее. Драйвер GSL3680 и любая панель `esp_lcd_touch`.
- [jef-sure/dgx-ge](https://components.espressif.com/components/jef-sure/dgx-ge) ([исходники](https://github.com/jef-sure/esp32-component-dgx-ge)): небольшой движок
  2D- и 2,5D-игр: индексный кадр, который отправляется по изменениям и
  увеличивается, картинки из архива во flash, персонажи, живущие по
  сценариям анимации, тайлы, маски, диалоги, микшер звука.
- [jef-sure/boards](https://components.espressif.com/components/jef-sure/boards) ([исходники](https://github.com/jef-sure/esp32-component-boards)): программа
  пишется один раз, а плата выбирается при сборке. Компонент настраивает
  дисплей, сенсор, звук, радио, кнопки и шины платы из своего каталога или
  своей собственной, или окно на компьютере, которое показывает дисплей
  выбранной платы; программа просит части по виду, а не по имени платы.
- [jef-sure/dgx-lvgl](https://components.espressif.com/components/jef-sure/dgx-lvgl) ([исходники](https://github.com/jef-sure/esp32-component-dgx-lvgl)): LVGL на
  дисплеях DGX, см. [LVGL поверх DGX](#lvgl-поверх-dgx).
- [jef-sure/board-setup](https://components.espressif.com/components/jef-sure/board-setup) ([исходники](https://github.com/jef-sure/esp32-component-board-setup)): Wi-Fi
  с телефона, время из сети и страница настроек. Устройство без сети
  показывает на дисплее QR-код, и приложение ESP BLE Provisioning передаёт ему
  сеть по BLE; страница настроек собирается при сборке из HTML-формы
  программы. Пример:
  [examples/flip_clock_demo](https://github.com/jef-sure/esp32-component-dgx/tree/main/examples/flip_clock_demo).
- [jef-sure/dgx-tcl-extra](https://components.espressif.com/components/jef-sure/dgx-tcl-extra) ([исходники](https://github.com/jef-sure/esp32-component-dgx-tcl-extra)): периферия и
  сеть для скриптов Tcl в DGX, командами и классами TclOO: АЦП, ШИМ, I²C,
  SPI, UART, Modbus, адресные светодиоды, звук, Wi-Fi, HTTP, MQTT, сокеты,
  время по SNTP и BLE. Команда, которая ждёт, ставит на паузу только свой
  скрипт. См. [Скрипты на Tcl](#скрипты-на-tcl).

## Проекты на DGX

- [handwritten-clock](https://github.com/jef-sure/handwritten-clock): часы с
  погодой рукописным шрифтом из кривых Безье. Цифры времени перетекают одна
  в другую, температура и название города пишутся штрих за штрихом, а
  погодный символ сделан из точек, которые перетекают в следующий символ.
  Работают на CYD и на Guition JC1060P470 и JC8012P4A1C — ESP32-P4 с
  дисплеем MIPI-DSI на 7 или 10,1 дюйма.
- [esp32-co2-station](https://github.com/jef-sure/esp32-co2-station):
  измеритель CO2 на ESP32-C3 с датчиком SCD41 и круглым дисплеем GC9A01 на
  1,28 дюйма: кольцевой индикатор и анимированные цифры точечного шрифта,
  показания уходят в Home Assistant по MQTT.
- [tcl_aircon](https://github.com/jef-sure/esp32-component-dgx-ui/blob/main/examples/tcl_aircon/README.md):
  настенная панель для кондиционера TCL, написанная на Tcl, — пример из
  DGX-UI. Она ставится вместо модуля Wi-Fi кондиционера и говорит с ним по
  UART, без облака: круговая шкала задаёт температуру, плитки выбирают
  режим, вентилятор и жалюзи. Без кондиционера панель изображает его сама,
  так что попробовать её можно на одной CYD.
- [dotview-clock](https://github.com/jef-sure/dotview-clock): часы на двух
  OLED SSD1351 128x128 на 1,5 дюйма под управлением ESP32, часы на одном и
  минуты на другом, точечные цифры перетекают друг в друга, есть погода и
  прогноз.

## Насколько быстро

Тест графики PDQ, который идёт с Adafruit_GFX, TFT_eSPI и LovyanGFX: DGX
запускает его как [examples/graphicstest](https://github.com/jef-sure/esp32-component-dgx/tree/main/examples/graphicstest), остальные — своим
скетчем, на тех же платах. Отсчёт времени кончается, когда у дисплея есть
последний пиксель. В «дисплей» каждый вызов рисует прямо на дисплее; в
«память» каждый тест рисует в 8-битный экран в памяти, который один раз
отправляется на дисплей.

Тест графики PDQ, итоги, микросекунды:

| Плата | Дисплей, шина | Прогон | DGX | LovyanGFX | TFT_eSPI 2.5.43 |
| --- | --- | --- | ---: | ---: | ---: |
| CYD, ESP32 | ILI9341, SPI на 40 МГц | дисплей | 2 856 245 | 1 890 211 | 1 940 743 |
| | | память | 550 236 | | 923 460 |
| Guition JC4827W543, ESP32-S3 | NV3041A, QSPI на 32 МГц | дисплей | 3 527 290 | 7 257 479 | |
| | | память | 419 567 | 410 279 | |
| Guition JC8012P4A1C, ESP32-P4 | JD9365 на 10 дюймов, MIPI-DSI | дисплей | 2 067 096 | 3 446 098 | |
| | | память | 1 783 020 | 3 111 056 | |

LovyanGFX на CYD — версии 1.2.7, собранная с ядром Arduino, как TFT_eSPI, на
двух других платах — 1.3.1, собранная ESP-IDF 5.5.4, как DGX.

Скетчи других библиотек ставят точки теста «Pixels» и отправляют каждый
проход логотипа между `startWrite()` и `endWrite()`, держа шину на всё это
время; DGX рисует их так же, одной пачкой каждый.

На QSPI LovyanGFX 1.3.1 не нарисовала верно ни на одной из двух плат, где
её пробовали. С её собственным файлом платы для JC4827W543 цвета выходят
инвертированными, окна встают не туда, а одиночные точки теряются; три
поправки в файле исправляют почти всё, но край окна иногда всё равно
неверен, а спрайт во весь экран не выводится, так что её время в памяти в
таблице — не время верной картинки. В LovyanGFX 1.3.2 эти ошибки
[исправлены](https://github.com/lovyan03/LovyanGFX/issues/1037); времена этой
платы в таблице — версии 1.3.1. На AMOLED с CO5300, Waveshare
ESP32-S3-Touch-AMOLED-1.32, 1.3.1 не нарисовала ничего. DGX рисует на обеих.

Заливки и картинки во всех библиотеках занимают столько, сколько передача
по проводу. На шине SPI у CYD мелкие фигуры в DGX медленнее: всё рисование
идёт через функции экрана и шины, один код для виртуального экрана и для
дисплеев SPI, QSPI и MIPI-DSI, и на SPI за это платит каждое маленькое
окно. На QSPI DGX рисует их вдвое быстрее LovyanGFX; на DSI она заливает
через PPA и быстрее в сумме, так же быстра в одиночных точках и медленнее в
линиях.

От мерцания никакая скорость всё равно не спасает: то, что рисуется на
панели по частям, видно по частям, как ни быстра шина. Картинку без
мерцания сначала готовят, а потом отправляют целиком, поэтому программа на
DGX рисует в памяти, см. [Анимация без мерцания](#анимация-без-мерцания).

Все тесты, другие платы, как мерили, опубликованные числа других библиотек
и что LovyanGFX рисует неверно:
[docs/benchmarks-ru.md](https://github.com/jef-sure/esp32-component-dgx/blob/main/docs/benchmarks-ru.md).

### Tcl рядом с Lua

[Скрипты на Tcl](#скрипты-на-tcl) занимают 54–66 % времени Lua 5.5.1 и 34 %
её ОЗУ. Четырнадцать небольших программ написаны на обоих языках и скомпилированы
на компьютере, оба интерпретатора работали из flash на ESP32, Waveshare ESP32-S3-Zero и ESP32-P4.

Время программы в миллисекундах, меньше — лучше, и наибольший расход ОЗУ на
ESP32 в КБ вместе с интерпретатором. Время на ESP32 и ESP32-S3 — среднее не менее пяти
сборок с разной раскладкой кода во flash, от которой зависит скорость:

| Задача | ESP32, Tcl | ESP32, Lua | S3, Tcl | S3, Lua | P4, Tcl | P4, Lua | ОЗУ, Tcl | ОЗУ, Lua |
| --- | ---: | ---: | ---: | ---: | ---: | ---: | ---: | ---: |
| `balls` | 8,0 | 7,2 | 6,0 | 5,4 | 2,7 | 2,6 | 5,1 | 12,1 |
| `circles` | 2,7 | 3,2 | 2,3 | 2,7 | 1,1 | 1,5 | 3,2 | 9,9 |
| `fire` | 48,0 | 227,2 | 30,6 | 185,2 | 14,0 | 109,0 | 15,4 | 65,8 |
| `heapsort` | 13,0 | 9,0 | 9,7 | 7,5 | 5,1 | 4,0 | 5,0 | 14,0 |
| `levenshtein` | 13,8 | 37,6 | 9,7 | 19,0 | 5,5 | 10,9 | 5,5 | 24,4 |
| `life` | 7,7 | 28,9 | 6,9 | 19,7 | 2,3 | 11,2 | 9,4 | 28,9 |
| `mandelbrot` | 13,5 | 15,5 | 10,2 | 12,6 | 6,2 | 6,5 | 3,2 | 10,0 |
| `maze` | 13,2 | 11,4 | 9,8 | 6,5 | 4,3 | 3,4 | 15,0 | 20,5 |
| `nmea` | 21,6 | 25,2 | 27,5 | 29,7 | 3,9 | 6,9 | 5,8 | 27,6 |
| `plasma` | 18,2 | 71,8 | 15,9 | 56,6 | 4,3 | 32,7 | 10,0 | 23,6 |
| `queens` | 9,8 | 8,1 | 6,6 | 6,7 | 3,6 | 3,7 | 3,9 | 10,8 |
| `sieve` | 4,3 | 5,0 | 3,4 | 4,3 | 1,8 | 2,1 | 5,4 | 25,3 |
| `sound` | 7,2 | 22,1 | 5,6 | 17,7 | 1,7 | 10,5 | 9,2 | 18,0 |
| `words` | 12,0 | 12,8 | 11,3 | 10,4 | 3,7 | 3,6 | 8,2 | 19,0 |

По среднему геометрическому четырнадцати задач программа на Tcl занимает 64 %
времени программы на Lua на ESP32, 66 % на ESP32-S3 и 54 % на ESP32-P4. Больше
всего Tcl впереди в `fire`, `life`, `plasma` и `sound`: одна команда,
`vector for` или `vector reduce`, считает выражение по всем числам массива, на ESP32-S3 и
ESP32-P4 — векторными инструкциями чипа. Lua впереди в `heapsort` и `maze` на
всех трёх платах, где Tcl работает в 1,2–1,5 раза дольше, в `queens`
на ESP32, в 1,2 раза, и в `balls`, на 5–13 %.

Flash Lua занимает меньше: 141 КБ на ESP32 с компилятором и четырьмя
библиотеками против примерно 300 КБ у Tcl с командами этих программ, оба
собраны с `-O2`. Из них 41 КБ — команды `vector`, которых нет в прошивке без
векторов. На чипе с 4 МБ flash и примерно 300 КБ свободного ОЗУ
килобайт flash обычно не так важен, как килобайт ОЗУ.

Что делает каждая программа и как мерили:
[Tcl рядом с Lua](https://github.com/jef-sure/esp32-component-dgx/blob/main/docs/benchmarks-ru.md#tcl-рядом-с-lua).

### Tcl рядом с MicroPython

Те же программы на Python, на MicroPython 1.29.0, работают дольше, чем на Tcl,
в 4,3 раза на ESP32, в 4,2 раза на ESP32-S3 и в 5,4 раза на ESP32-P4, по
среднему геометрическому четырнадцати задач. Время в миллисекундах.
ОЗУ — сколько самое большее было занято на ESP32, в КБ, у MicroPython вместе с
ещё не собранным мусором:

| Задача | ESP32, Tcl | ESP32, MicroPython | S3, Tcl | S3, MicroPython | P4, Tcl | P4, MicroPython | ОЗУ, Tcl | ОЗУ, MicroPython |
| --- | ---: | ---: | ---: | ---: | ---: | ---: | ---: | ---: |
| `balls` | 8,0 | 16,3 | 6,0 | 13,4 | 2,7 | 7,3 | 5,1 | 26,2 |
| `circles` | 2,7 | 6,3 | 2,3 | 5,2 | 1,1 | 2,9 | 3,2 | 0,7 |
| `fire` | 48,0 | 772,7 | 30,6 | 633,5 | 14,0 | 350,6 | 15,4 | 31,1 |
| `heapsort` | 13,0 | 35,1 | 9,7 | 28,7 | 5,1 | 15,3 | 5,0 | 2,8 |
| `levenshtein` | 13,8 | 46,0 | 9,7 | 34,2 | 5,5 | 19,9 | 5,5 | 42,8 |
| `life` | 7,7 | 42,9 | 6,9 | 34,9 | 2,3 | 19,8 | 9,4 | 13,3 |
| `mandelbrot` | 13,5 | 132,9 | 10,2 | 111,8 | 6,2 | 55,8 | 3,2 | 54,7 |
| `maze` | 13,2 | 42,9 | 9,8 | 34,5 | 4,3 | 20,9 | 15,0 | 10,3 |
| `nmea` | 21,6 | 22,4 | 27,5 | 21,3 | 3,9 | 6,2 | 5,8 | 19,2 |
| `plasma` | 18,2 | 250,2 | 15,9 | 174,2 | 4,3 | 97,7 | 10,0 | 54,7 |
| `queens` | 9,8 | 32,1 | 6,6 | 23,7 | 3,6 | 12,6 | 3,9 | 1,3 |
| `sieve` | 4,3 | 18,7 | 3,4 | 15,2 | 1,8 | 8,5 | 5,4 | 13,3 |
| `sound` | 7,2 | 78,1 | 5,6 | 64,3 | 1,7 | 34,4 | 9,2 | 5,2 |
| `words` | 12,0 | 29,8 | 11,3 | 18,8 | 3,7 | 8,4 | 8,2 | 26,9 |

MicroPython впереди в `nmea` на ESP32-S3. Ядро его интерпретатора лежит в
IRAM, а весь код Tcl работал из flash.

При запуске MicroPython берёт кучу 64 КБ, сколько бы ни было нужно программе.
Прошивку можно собрать и с меньшей, тогда большинству этих программ хватает
меньшего ОЗУ, чем занимает Tcl.

Как мерили и какая наименьшая куча нужна каждой программе:
[Tcl рядом с MicroPython](https://github.com/jef-sure/esp32-component-dgx/blob/main/docs/benchmarks-ru.md#tcl-рядом-с-micropython).

## Что входит в библиотеку

- Драйверы панелей ST7735, ST7789, ST7796S, ILI9341, ILI9342, NV3041A, NV3007, ST77916,
  GC9A01, GC9107, GC9B72, SSD1351, SSD1306,
  SSD1309, SH1106, ST7565R, ST7920, SSD1322, JD9165, JD9365, ST7701S и AXS15231B,
  CO5300 для AMOLED, SSD1680 для электронной бумаги в чёрном, белом и
  красном, IT8951 для электронной бумаги с 16 оттенками серого; панели на
  параллельном RGB, описанные своими таймингами.
- Шины SPI, QSPI, I2C, 8-битная параллельная (I80), параллельная RGB и
  MIPI-DSI, каждая на тех чипах, где она есть: см. [Чипы](#чипы).
- Цветной виртуальный экран в ОЗУ и монохромный виртуальный экран в 1 бит.
  Они полезны и сами по себе, и как промежуточные буферы для анимации, и как
  теневые буферы за монохромными контроллерами. Виртуальный экран уходит на
  дисплей или на другой экран как есть или крупнее — квадратами или со
  сглаживанием (Scale2x, Scale3x и их варианты SFX), — повёрнутым или
  отражённым, с прозрачными пикселями; 8-битный — через таблицу цветов.
- Картинка, которая рисуется и отправляется полосами, на любом цветном
  дисплее: программа рисует изменившееся по кускам в небольших буферах
  внутренней памяти. Экрану AMOLED с CO5300 тогда не нужна копия в памяти,
  панели RGB — второй кадровый буфер, а кадры привязаны к развёртке и не
  рвутся.
- Один полупрозрачный слой наложения на экран, который подмешивается во
  всё, что приходит из виртуального экрана: например, кнопки поверх игры.
- Спрайты и значки в 1, 4 или 8 бит на пиксель, хранящиеся во flash и
  рисуемые в 8-битный виртуальный экран с картой цветов, с обрезкой,
  отражением и поворотом; значок одного цвета прямо на любом дисплее;
  картинка в цветах дисплея, показанная из flash без копии в ОЗУ.
- Картинки, сделанные из файлов PNG, JPEG и SVG при сборке программы, SVG —
  в размере в точках, миллиметрах или доле дисплея, в любой глубине
  виртуального экрана, если нужно — с сокращением числа цветов и
  рассеиванием ошибки; они вкладываются в прошивку с выравниванием и
  читаются на месте или читаются из файловой системы или из сети; значки и
  картинки с мягкими краями; анимации из файлов GIF.
- Пакет файлов: каталог, из которого сборка делает образ romfs с версией и
  контрольной суммой; он читается на месте в разделе flash или в памяти либо
  по частям с карты SD; картинки, шрифты и скрипты Tcl, сделанные сборкой,
  попадают в него одним словом в CMake.
- Картинки JPEG на любом экране собственным декодером DGX, блоками, без
  всей картинки в памяти, на двух процессорах там, где они есть у чипа, и
  векторными инструкциями ESP32-S3; на ESP32-P4 — его железом.
- Снимки экрана, снятые с устройства через его консоль и превращённые на
  компьютере в файлы `.dgxi` и картинки PNG скриптом
  `tools/dgx_snapshot.py`.
- Таблицы цветов для 8-битных виртуальных экранов: из палитры, градиент
  между двумя цветами, затухания и вспышки без перерисовки кадра.
- Дизеринг на 16-битных экранах: плавные градиенты, затухающие картинки и
  текстуры не распадаются на полосы.
- Двухголовый компоновщик (`vscreen_2h`), который показывает два дочерних
  экрана как один логический.
- Примитивы рисования — пиксели, линии, линии пером через список точек,
  прямоугольники с прямыми или скруглёнными углами, круги, эллипсы, их дуги
  и секторы, треугольники, залитые и текстурированные четырёхугольники,
  прокрутка прямоугольника в любую сторону — и помощник для дугового
  индикатора, с жёсткими или мягкими краями. У четырёхугольника с текстурой
  углы могут лежать между пикселями, тексели — смешиваться, края — быть
  мягкими, возможна перспектива, текстура может быть 8-битной с прозрачными
  частями или с непрозрачностью каждого тексела.
- Фигуры, положение которых задаётся между пикселями: кольца, дуги и
  секторы с круглыми или прямыми концами, клинья для стрелок, эллипсы,
  прямоугольники со скруглёнными углами, многоугольники и линии через
  точки, прямые или плавные; с заливкой цветом или линейным или радиальным
  градиентом, непрозрачной или полупрозрачной, с жёсткими или мягкими
  краями, на любом экране.
- Одни и те же вызовы для любого дисплея, чтобы повернуть его, включить и
  выключить подсветку, погасить и снова показать картинку и задать яркость
  OLED.
- Вывод текста в UTF-8 в 8 ориентациях, поиск глифов, раскладка и измерение
  размеров текста, шрифты в 2 или 4 бита на пиксель с мягкими (сглаженными)
  краями и небольшой помощник для морфинга, анимации от глифа к глифу.
- Рукописные шрифты: символы хранятся как пути пера из кривых Безье и
  пишутся в любом размере пером любой толщины, с соединёнными буквами, сразу
  или штрих за штрихом в темпе пера.
- `font2c`, инструмент для компьютера, который превращает шрифты вроде
  TTF/BDF и рукописные шрифты редактора hw-fonts в пары исходников C (`.c`
  и `.h`), и набор уже конвертированных шрифтов в `src/fonts/`; редактор
  шрифтов, в котором глифы этих шрифтов исправляются руками, а исправления
  сохраняются патчами, которые применяет `font2c`.
- Шрифты, сделанные при сборке по запросам, объявленным в CMake программой
  и её компонентами: начертание, подобранное по правилам или названное
  точно, размер в пунктах, миллиметрах или пикселях, только те буквы,
  которые есть в текстах, один шрифт на начертание и размер.

## Чипы

DGX написана для любого чипа ESP32, который поддерживает ESP-IDF. К железу
она обращается через ESP-IDF: через его драйверы, а на SPI — через функции
`spi_ll_*` его низкоуровневого слоя, которые есть у каждого чипа. То, чем
чипы различаются, например самая длинная передача SPI или может ли DMA
читать PSRAM, берётся из описания чипа в ESP-IDF. Шина предлагается в
`menuconfig` только на том чипе, у которого есть её периферия; драйверы
панелей и всё, что рисует, одинаковы на любом чипе.

Шины на каждом чипе и чипы, на которых DGX запускалась:

| Чип | SPI, QSPI, I2C | 8-битная параллельная (I80) | Параллельная RGB | MIPI-DSI | Запускалась на платах |
| --- | --- | --- | --- | --- | --- |
| ESP32 | да | да | — | — | да |
| ESP32-S2 | да | да | — | — | — |
| ESP32-S3 | да | да | да | — | да |
| ESP32-C3 | да | — | — | — | да |
| ESP32-C2, ESP32-C5, ESP32-C6, ESP32-C61, ESP32-H2 | да | — | — | — | — |
| ESP32-P4 | да | да | да | да | да |
| ESP32-S31 | да | да | да | — | да |

Среди плат: CYD с ESP32 и ILI9341 на SPI; ESP32-C3 с GC9A01 на SPI; Guition
JC4827W543 с ESP32-S3 и NV3041A на QSPI, Waveshare
ESP32-S3-Touch-AMOLED-1.32 с CO5300 на QSPI и Guition JC3248W535 с AXS15231B
на QSPI; Guition JC1060P470, JC8012P4A1C и JC4880P443C с ESP32-P4 и
дисплеями MIPI-DSI; Guition JC1060F570C с ESP32-S31 и дисплеем на
параллельном RGB. Для остальных чипов программа со всеми драйверами и
всеми заголовками DGX собирается в ESP-IDF 5.5.4 и 6.1 без единого
предупреждения от DGX. Собирается она и для ESP32-H21 и ESP32-H4,
которые в ESP-IDF 6.1 есть как предварительные цели (preview), как и сам
ESP32-S31.

На чипах C и H `SPI2_HOST` — единственный хост SPI для дисплеев, а у
ESP32-C2, C3, C6 и H2 нет PSRAM: экран, который хранится в памяти, как у
драйвера CO5300 (434 КБ при 466x466), туда не помещается. Экран
CO5300 или AXS15231B с `no_copy` ничего такого не хранит, см.
[Поддерживаемые панели](https://github.com/jef-sure/esp32-component-dgx/blob/main/docs/panels-ru.md).

## Документация

Кроме рецептов:

| Документ | Что в нём |
| --- | --- |
| [Первые шаги](https://github.com/jef-sure/esp32-component-dgx/blob/main/docs/first-steps-ru.md) ([en](https://github.com/jef-sure/esp32-component-dgx/blob/main/docs/first-steps-en.md)) | с нуля до своих программ: ESP-IDF, плата, пять небольших программ |
| [Справочник API](https://github.com/jef-sure/esp32-component-dgx/blob/main/docs/api-ru.md) ([en](https://github.com/jef-sure/esp32-component-dgx/blob/main/docs/api-en.md)) | все вызовы по заголовкам, флаги, цвета и таблицы, шины, пакеты, несколько задач, ориентация, опции Kconfig, известные ограничения |
| [Рецепты на каждый день](https://github.com/jef-sure/esp32-component-dgx/blob/main/docs/cookbook-ru.md) ([en](https://github.com/jef-sure/esp32-component-dgx/blob/main/docs/cookbook-en.md)) | рецепты по темам, их список — в разделе [Ещё рецепты](#ещё-рецепты), и мелкие задачи любой программы: текст по правому краю или по центру, значение, которое меняется на месте, перенос текста по ширине, знак градуса, кнопка, полоса прогресса, значок батареи, приглушённая подсветка, обрезка, два дисплея, картинка, которая выглядит неправильно |
| [Поддерживаемые панели](https://github.com/jef-sure/esp32-component-dgx/blob/main/docs/panels-ru.md) ([en](https://github.com/jef-sure/esp32-component-dgx/blob/main/docs/panels-en.md)) | контроллеры, их конструкторы и опции, панель своего модуля |
| [Шрифты, сделанные при сборке](https://github.com/jef-sure/esp32-component-dgx/blob/main/docs/fonts-ru.md) ([en](https://github.com/jef-sure/esp32-component-dgx/blob/main/docs/fonts-en.md)) | запросы, размеры, буквы, правила, лицензии, мягкие края, патчи |
| [Картинки из PNG](https://github.com/jef-sure/esp32-component-dgx/blob/main/docs/pictures-ru.md) ([en](https://github.com/jef-sure/esp32-component-dgx/blob/main/docs/pictures-en.md)) | запросы картинок, три вида наборов, цвета, файлы, которые сборка делает и вкладывает в прошивку, формат |
| [Пакет файлов в отдельном разделе flash](https://github.com/jef-sure/esp32-component-dgx/blob/main/docs/romfs-ru.md) ([en](https://github.com/jef-sure/esp32-component-dgx/blob/main/docs/romfs-en.md)) | картинки, шрифты, тексты и скрипты отдельно от прошивки: раздел, вызов в CMake, чтение файлов, версии, карта SD, формат romfs |
| [font2c](https://github.com/jef-sure/esp32-component-dgx/blob/main/font2c/README.md), [редактор шрифтов](https://github.com/jef-sure/esp32-component-dgx/blob/main/font-editor/README.md) | конвертация шрифтов руками, исправление глифов |
| [Рукописный текст](https://github.com/jef-sure/esp32-component-dgx/blob/main/docs/handwriting-ru.md) ([en](https://github.com/jef-sure/esp32-component-dgx/blob/main/docs/handwriting-en.md)), [перо](https://github.com/jef-sure/esp32-component-dgx/blob/main/docs/pen-ru.md) ([en](https://github.com/jef-sure/esp32-component-dgx/blob/main/docs/pen-en.md)) | рукописные шрифты, письмо в темпе пера, мягкое перо и во что оно обходится |
| [Морфинг](https://github.com/jef-sure/esp32-component-dgx/blob/main/docs/morphing-ru.md) ([en](https://github.com/jef-sure/esp32-component-dgx/blob/main/docs/morphing-en.md)) | морфинг точек и его рендереры |
| [Дисплей MIPI-DSI](https://github.com/jef-sure/esp32-component-dgx/blob/main/docs/dsi-usage-ru.md) ([en](https://github.com/jef-sure/esp32-component-dgx/blob/main/docs/dsi-usage-en.md)), [как он устроен](https://github.com/jef-sure/esp32-component-dgx/blob/main/docs/dsi-display-ru.md) ([en](https://github.com/jef-sure/esp32-component-dgx/blob/main/docs/dsi-display-en.md)) | работа с дисплеями DSI на ESP32-P4 и замеры, на которых она построена |
| [Дисплей на параллельном RGB](https://github.com/jef-sure/esp32-component-dgx/blob/main/docs/rgb-display-ru.md) ([en](https://github.com/jef-sure/esp32-component-dgx/blob/main/docs/rgb-display-en.md)) | дисплеи RGB на ESP32-S3 и ESP32-S31: как шина отправляет кадр, Sunton ESP32-8048S070 и Guition JC1060F570C, во что это обходится процессору |
| [Окно на компьютере](https://github.com/jef-sure/esp32-component-dgx/blob/main/docs/host-window-ru.md) ([en](https://github.com/jef-sure/esp32-component-dgx/blob/main/docs/host-window-en.md)) | несколько окон, мышь и клавиатура, числа в заголовке, скрипты, цель linux в ESP-IDF |
| [Скетч Arduino](https://github.com/jef-sure/esp32-component-dgx/blob/main/docs/arduino-ru.md) ([en](https://github.com/jef-sure/esp32-component-dgx/blob/main/docs/arduino-en.md)) | библиотеки Arduino на одной шине с дисплеем, PlatformIO |
| [Замеры скорости](https://github.com/jef-sure/esp32-component-dgx/blob/main/docs/benchmarks-ru.md) ([en](https://github.com/jef-sure/esp32-component-dgx/blob/main/docs/benchmarks-en.md)) | числа, на которых стоит раздел [Насколько быстро](#насколько-быстро) |
| [AMOLED-панели с CO5300](https://github.com/jef-sure/esp32-component-dgx/blob/main/docs/co5300-ru.md) ([en](https://github.com/jef-sure/esp32-component-dgx/blob/main/docs/co5300-en.md)) | платы Waveshare и LilyGO с круглым или прямоугольным AMOLED на QSPI: выводы, законченная программа, чётные окна, разрывы кадра, скорость вместе с Wi-Fi |
| [18-битный цвет](https://github.com/jef-sure/esp32-component-dgx/blob/main/docs/18-bit-pixels-ru.md) ([en](https://github.com/jef-sure/esp32-component-dgx/blob/main/docs/18-bit-pixels-en.md)), [короткий первый кусок](https://github.com/jef-sure/esp32-component-dgx/blob/main/docs/first-piece-ru.md) ([en](https://github.com/jef-sure/esp32-component-dgx/blob/main/docs/first-piece-en.md)), [NV3041A платы JC4827W543](https://github.com/jef-sure/esp32-component-dgx/blob/main/docs/nv3041a-ru.md) ([en](https://github.com/jef-sure/esp32-component-dgx/blob/main/docs/nv3041a-en.md)) | RGB666 на панелях SPI и параллельных, как картинка раньше начинает идти по проводу, трудная панель QSPI и как с ней справились |
| [Как DGX устроена и проверяется](https://github.com/jef-sure/esp32-component-dgx/blob/main/docs/development-en.md) (на английском) | как части сочетаются друг с другом, тесты на компьютере, устройство репозитория |
| [Скрипты Tcl](https://github.com/jef-sure/esp32-component-dgx/blob/main/docs/tcl-ru.md) ([en](https://github.com/jef-sure/esp32-component-dgx/blob/main/docs/tcl-en.md)) | как начать, основы Tcl, полное руководство и C API интерпретатора |
| [API DGX 1.0](https://github.com/jef-sure/esp32-component-dgx/blob/main/docs/changes-1.0-en.md) (на английском) | что 1.0 обещает сохранять и как перейти к ней с 0.12 и более ранних |

## Лицензия

Copyright (c) 2021-2026 Anton Petrusevich. См. [LICENSE](https://github.com/jef-sure/esp32-component-dgx/blob/main/LICENSE).

Шрифты в `src/fonts/` распространяются по лицензиям тех шрифтов, из которых
они сделаны: [src/fonts/README.md](https://github.com/jef-sure/esp32-component-dgx/blob/main/src/fonts/README.md) называет лицензию
каждого, а в [src/fonts/licenses](https://github.com/jef-sure/esp32-component-dgx/tree/main/src/fonts/licenses) лежат их тексты.

`src/jpeg/tjpgd.c` и `src/jpeg/tjpgd.h` — это TJpgDec R0.03, Copyright (C)
2021 ChaN, изменённый для DGX, на условиях, записанных в начале каждого из
них.

`src/draw/qrcodegen_priv.h` — это QR Code generator library 1.8.0, Copyright
(c) Project Nayuki, лицензия MIT, изменённая для DGX, на условиях, записанных
в её начале.
