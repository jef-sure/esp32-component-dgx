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
  - [Монохромный OLED](#монохромный-oled)
  - [Электронная бумага: чёрный, белый и красный](#электронная-бумага-чёрный-белый-и-красный)
  - [Текст своим шрифтом](#текст-своим-шрифтом)
  - [Шрифты, сделанные при сборке](#шрифты-сделанные-при-сборке)
  - [Текст с мягкими краями](#текст-с-мягкими-краями)
  - [Кольцевой индикатор](#кольцевой-индикатор)
  - [Циферблат со стрелкой](#циферблат-со-стрелкой)
  - [Круговая диаграмма, дуги, значок Wi-Fi](#круговая-диаграмма-дуги-значок-wi-fi)
  - [График](#график)
  - [График с осями](#график-с-осями)
  - [Круг с мягким краем](#круг-с-мягким-краем)
  - [Фигуры с градиентами, полупрозрачные, между пикселями](#фигуры-с-градиентами-полупрозрачные-между-пикселями)
  - [Прокрутка текста](#прокрутка-текста)
  - [Картинка любого размера под любым углом](#картинка-любого-размера-под-любым-углом)
  - [Увеличенная пиксельная графика](#увеличенная-пиксельная-графика)
  - [Спрайт или значок из flash](#спрайт-или-значок-из-flash)
  - [Значок или логотип прямо на дисплее](#значок-или-логотип-прямо-на-дисплее)
  - [Картинки из файлов PNG](#картинки-из-файлов-png)
  - [Картинка JPEG](#картинка-jpeg)
  - [Файлы в отдельном разделе flash (romfs)](#файлы-в-отдельном-разделе-flash-romfs)
  - [Палитра, затухание и вспышка](#палитра-затухание-и-вспышка)
  - [Плавный переход между двумя картинками](#плавный-переход-между-двумя-картинками)
  - [Мягкая фигура как штамп](#мягкая-фигура-как-штамп)
  - [Полупрозрачные кнопки поверх картинки](#полупрозрачные-кнопки-поверх-картинки)
  - [Морфинг одного глифа в другой](#морфинг-одного-глифа-в-другой)
  - [Рукописный текст](#рукописный-текст)
  - [Морфинг рукописного текста](#морфинг-рукописного-текста)
  - [Дисплей MIPI-DSI без разрывов](#дисплей-mipi-dsi-без-разрывов)
  - [Поворот экрана](#поворот-экрана)
  - [Рисование из нескольких задач](#рисование-из-нескольких-задач)
  - [Скетч Arduino](#скетч-arduino)
  - [LVGL поверх DGX](#lvgl-поверх-dgx)
  - [Эффект на компьютере](#эффект-на-компьютере)
  - [Скрипты на Tcl](#скрипты-на-tcl)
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
idf.py add-dependency "jef-sure/dgx^0.13.2"
```

или вписать в `main/idf_component.yml` самому:

```yaml
dependencies:
  jef-sure/dgx: "^0.13.2"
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

Короткие ответы на то, что ищут в первую очередь. Почти каждый рецепт
называет полный пример, который можно запустить и прочитать; функции
перечислены в
[справочнике API](https://github.com/jef-sure/esp32-component-dgx/blob/main/docs/api-ru.md#справочник-api).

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

### Монохромный OLED

Работают те же вызовы рисования. Цвет либо включён (не ноль), либо выключен
(ноль), а свой буфер в ОЗУ драйвер отправляет на панель сам.

```c
#include "bus/dgx_i2c_esp32.h"
#include "drivers/ssd1306.h"
#include "fonts/TerminusTTFMedium12.h"

dgx_bus_protocols_t *bus = dgx_i2c_init(I2C_NUM_0, 0x3C, GPIO_NUM_21, GPIO_NUM_22, 400000);
dgx_screen_t *oled = dgx_ssd1306_init(bus, GPIO_NUM_NC, DGX_SSD1306_128X64, false);

dgx_fill_rectangle(oled, 0, 0, oled->width, oled->height, 0);
const dgx_font_context_t text = {.scr = oled, .font = &TerminusTTFMedium12, .color = 1};
dgx_font_draw(&text, 0, 12, "Hello OLED");
```

Любая монохромная панель здесь рисуется в виртуальный экран в ОЗУ, а
драйвер отправляет на панель то, что изменилось: SSD1306, SSD1309, SH1106 и
ST7565R держат страничный экран, уложенный так, как контроллер ждёт свои
байты, ST7920 — обычный виртуальный экран в 1 бит на пиксель.
Вне пакета изменённый прямоугольник уходит на панель после каждого
примитива, так что кадр, нарисованный несколькими вызовами, может быть виден
недорисованным. Если обернуть кадр в пакет, он дойдёт до панели одной
передачей, без мерцания и без второго экрана в программе:

```c
dgx_screen_batch_begin(oled);
draw_frame(oled);               // clear, text, figures: nothing is sent yet
dgx_screen_batch_end(oled); // the changed rectangle goes to the panel once
```

### Электронная бумага: чёрный, белый и красный

Рисование меняет только картинку в ОЗУ, которая хранится так, как её
принимает контроллер: две плоскости по биту на пиксель, 9,5 КБ для модуля
2,9". Панель показывает её по вызову `dgx_ssd1680_refresh()`: вся панель
меняется примерно за 20 с, несколько раз мигая, и держит картинку без
питания. Цвет — одна из трёх красок, `DGX_BWR_BLACK`, `DGX_BWR_WHITE` и
`DGX_BWR_RED`; `dgx_rgb_to_bwr` превращает любой другой цвет в ближайшую из
них, как в `DGX_ORANGE(dgx_rgb_to_bwr)`. Новый экран белый.

```c
#include "bus/dgx_spi_esp32.h"
#include "dgx_bits.h"
#include "drivers/ssd1680.h"
#include "fonts/DejaVuSansBook32.h"

dgx_bus_protocols_t *bus = dgx_spi_init(SPI3_HOST, SPI_DMA_CH_AUTO, GPIO_NUM_23, GPIO_NUM_NC, GPIO_NUM_18,
                                        GPIO_NUM_5, GPIO_NUM_17, 10 * 1000 * 1000); // MOSI, MISO, SCK, CS, D/C
dgx_screen_t *paper = dgx_ssd1680_init(bus, GPIO_NUM_16, GPIO_NUM_4, DGX_SSD1680_128X296_BWR); // RES, BUSY
// 296x128, the module lying with its pins on the right
dgx_screen_orientation(paper, DgxScreenLeftRight, DgxScreenBottomTop, true);

dgx_font_context_t text = {.scr = paper, .font = &DejaVuSansBook32, .color = DGX_BWR_BLACK};
dgx_font_draw(&text, 8, 34, "Hello");
dgx_fill_rectangle(paper, 8, 44, 280, 6, DGX_BWR_RED);
dgx_ssd1680_refresh(paper); // returns once the picture is sent
while (dgx_ssd1680_busy(paper)) vTaskDelay(pdMS_TO_TICKS(100));
```

Пока панель меняется, программа может рисовать следующую картинку;
следующий вызов драйвера дождётся конца. Цвета здесь — не уровни, которые
смешиваются, поэтому шрифт с мягкими краями рисуется с `DGX_FONT_MONO`.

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

### Шрифты, сделанные при сборке

Программа и компоненты, которыми она пользуется, объявляют нужные шрифты в
своих файлах CMakeLists: буквы, размер и начертание каждого. DGX делает их
все при сборке программы, один шрифт на начертание и размер, и даёт каждому
запросу свой шрифт, константу `dgx_font_<запрос>`. Руками ничего запускать
не нужно.

```cmake
# main/CMakeLists.txt, after idf_component_register()
dgx_fonts_board(PIXELS 320 240 MM 57.6 43.2)             # the display, for sizes in millimeters
dgx_fonts_rules(../fonts.rules)                          # which faces may be used at which sizes
dgx_font_need(body SIZE 3mm MONO TEXTS strings.txt)      # a monospaced face picked by the rules, with the characters of the strings
dgx_font_need(title SIZE 5mm POSTSCRIPT DejaVuSans-Bold TEXTS strings.txt)  # an exact face, 5 mm high
dgx_font_need(clock DGX DejaVuSansBook32 LETTERS "0123456789:")             # one of DGX's fonts, used as is; its characters are checked
```

```c
#include "dgx_fonts.h"

const dgx_font_context_t body = {.scr = scr, .font = &dgx_font_body, .color = ink};
dgx_font_draw(&body, 10, 40, "Привет");
```

Шрифт делает `font2c` на машине сборки из TTF или OTF или из любого файла
шрифта, который назван в запросе (BDF — в том размере, который в нём есть),
с буквами текстов запроса и никакими другими; в готовом шрифте эти буквы
уже должны быть, иначе сборка останавливается. Машине сборки нужны
компилятор C с FreeType и fontconfig; проекту без запросов ничего
дополнительно не нужно. Запросы, размеры, буквы, правила, запросы из
компонента и что получается при сборке:
[docs/fonts-ru.md](https://github.com/jef-sure/esp32-component-dgx/blob/main/docs/fonts-ru.md)
([English](https://github.com/jef-sure/esp32-component-dgx/blob/main/docs/fonts-en.md)). Пример: [fonts_demo](https://github.com/jef-sure/esp32-component-dgx/tree/main/examples/fonts_demo).

DGX не проверяет лицензии шрифтов, это дело автора программы. Каждая сборка
перечисляет в `build/dgx_fonts/fonts-used.txt` все шрифты, которыми
пользуется программа, с тем, что их файл говорит о своей лицензии. Строка
`deny` в правилах не пускает шрифт, даже если компонент просит его по
имени; правило `strict` пропускает только шрифты, разрешённые правилами. См.
[Шрифты и лицензии](https://github.com/jef-sure/esp32-component-dgx/blob/main/docs/fonts-ru.md#шрифты-и-лицензии).

Шрифт может быть и файлом байтов, `.dgxf`, который программа читает во
время работы вызовом `dgx_font_file_load()` — из файловой системы, из сети
или вложенным в её образ: `dgx_fonts_files()` в CMake записывает так все
шрифты программы, а `font2c -bin` — шрифт, сделанный руками. См.
[Шрифт файлом байтов](https://github.com/jef-sure/esp32-component-dgx/blob/main/docs/fonts-ru.md#шрифт-файлом-байтов).

### Текст с мягкими краями

Шрифт в 4 бита на пиксель сглажен: он хранит, какую долю каждого пикселя
закрывает буква, и края букв смешиваются с тем, что под ними, а не стоят
ступеньками. Такой шрифт просят словом `BITS 4` (`BITS 2` даёт шрифт меньше,
с более грубыми краями) или ключом `font2c -b 4`:

<picture>
  <source media="(prefers-color-scheme: dark)" srcset="https://raw.githubusercontent.com/jef-sure/esp32-component-dgx/main/docs/images/soft-text-dark.png">
  <img src="https://raw.githubusercontent.com/jef-sure/esp32-component-dgx/main/docs/images/soft-text-light.png" width="500" alt="DejaVu Sans 16 px в один бит и в 4 бита на пиксель, в натуральную величину и вчетверо крупнее">
</picture>

```cmake
dgx_font_need(label SIZE 16px POSTSCRIPT DejaVuSans BITS 4 TEXTS strings.txt)
```

Рисуется он через контекст: экран, шрифт, цвета и флаги, которые программа
держит для одного вида текста; контекст передаётся в `dgx_font_draw()`
вместе с местом и текстом. Контекст заполняют по именам полей; всё
пропущенное равно нулю, а это значит: без поворота, в размер шрифта, без
флагов.

```c
#include "dgx_fonts.h"

const dgx_font_context_t label = {.scr = lcd, .font = &dgx_font_label, .color = ink, .bg = paper, .flags = DGX_FONT_BG};
int x = 10;
x += dgx_font_draw(&label, x, 40, "Привет, ");       // returns how far the text goes along its line
dgx_font_draw(&label, x, 40, "мир");
```

Откуда берутся цвета под краем:

- Виртуальный экран в 12, 16, 18 или 24 бита и дисплей DSI хранят свои
  пиксели, и края смешиваются с ними: тексту поверх картинки флаг не нужен.
  На 8-битном виртуальном экране пиксель — это количество чернил, и
  смешиваются количества; на 4-битном, какой держит SSD1322, — уровень
  серого. На экране в 4 или 8 бит, пиксели которого — индексы в таблице
  цветов, смешанные края выходят не теми цветами: там рисуйте с
  `DGX_FONT_MONO`.
- Дисплей за шиной (ILI9341, ST7789, ...) прочитать нельзя, поэтому бумагу
  называет программа: `DGX_FONT_BG` смешивает края с `bg`, а
  `DGX_FONT_FILL` ещё и закрашивает этим цветом клетку текста на высоту
  шрифта: число, нарисованное заново поверх себя, заменяет прежнее без
  стирания. Поле, `.field` и `.align` контекста, — это такая клетка заданной
  программой ширины, в которой текст стоит в начале, посередине или в
  конце: от длинного числа под коротким ничего не остаётся, а строка таблицы
  рисуется одним вызовом. На дисплее в 16 бит на пиксель клетка уходит за
  один проход, каждая её точка пишется один раз, поэтому число не мигает; на
  дисплее в 18 или 24 бита сначала закрашивается клетка, а потом рисуются
  буквы, и число, которое там не должно мигать, рисуют в виртуальный экран и
  отправляют целиком. Без обоих флагов такой дисплей и экран в один бит
  рисуют шрифт, обрезанный до одного бита, как его где угодно просит
  `DGX_FONT_MONO`. После такой обрезки мелкий шрифт выходит тяжелее, а
  штрихи у него неровные, один на пиксель шире соседнего, смотря как каждый
  лёг на пиксели: назовите бумагу или возьмите шрифт в один бит.
- `DGX_FONT_HARD` рисует целиком каждый пиксель, которого касается буква:
  так стирают мягкий текст, который, нарисованный заново цветом бумаги,
  оставил бы ореол.

Какой из трёх способов выбрать, что каждый пишет и что оставляет и сколько
стоит клетка `DGX_FONT_FILL`:
[Бумага текста](https://github.com/jef-sure/esp32-component-dgx/blob/main/docs/api-ru.md#бумага-текста-без-флага-dgx_font_bg-или-dgx_font_fill)
в справочнике API.

Шрифты в один бит тоже рисуются через контекст, как прежде, а старые вызовы
рисуют мягкий шрифт так же, как контекст без флагов. Пример:
[soft_text_demo](https://github.com/jef-sure/esp32-component-dgx/tree/main/examples/soft_text_demo); глубина, её цена во flash и
ограничения: [Мягкие края](https://github.com/jef-sure/esp32-component-dgx/blob/main/docs/fonts-ru.md#мягкие-края) в docs/fonts-ru.md.

### Кольцевой индикатор

<picture>
  <source media="(prefers-color-scheme: dark)" srcset="https://raw.githubusercontent.com/jef-sure/esp32-component-dgx/main/docs/images/gauge-dark.png">
  <img src="https://raw.githubusercontent.com/jef-sure/esp32-component-dgx/main/docs/images/gauge-light.png" width="480" alt="Кольцевой индикатор при трёх значениях">
</picture>

```c
#include "dgx_gauge.h"

static uint32_t gauge_color(void *user_data, int value) {
    return value < 70 ? DGX_GREEN(dgx_rgb_to_16) : DGX_RED(dgx_rgb_to_16);
}

dgx_gauge_t gauge;
const dgx_gauge_options_t ring = {
    .center_x         = scr->width / 2,
    .center_y         = scr->height / 2,
    .inner_radius     = 40,
    .width            = 12,                          // ring width
    .start_angle      = 135.0f,                      // degrees
    .sweep_degrees    = 270,                         // clockwise
    .min_value        = 0,
    .max_value        = 100,
    .background_color = DGX_DARKGREY(dgx_rgb_to_16), // color of the inactive steps
    .color            = gauge_color,
};
dgx_gauge_setup(&gauge, scr, &ring);            // draws the empty ring

dgx_gauge_set_value(&gauge, 42);                // redraws only the steps that changed
```

С `.soft = true` и `.around_color`, цветом вокруг кольца, края кольца мягкие
и смешиваются с этим цветом.
Пример: [examples/soft_shapes_demo](https://github.com/jef-sure/esp32-component-dgx/tree/main/examples/soft_shapes_demo), сцена GAUGE.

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

### Круговая диаграмма, дуги, значок Wi-Fi

Углы — в градусах, против часовой стрелки, 0 смотрит вправо. Эллипс с
равными радиусами — это круг.

<picture>
  <source media="(prefers-color-scheme: dark)" srcset="https://raw.githubusercontent.com/jef-sure/esp32-component-dgx/main/docs/images/figures-dark.png">
  <img src="https://raw.githubusercontent.com/jef-sure/esp32-component-dgx/main/docs/images/figures-light.png" width="700" alt="Круговая диаграмма, секторы, дуги, нарисованные перьями разной толщины, и значок Wi-Fi">
</picture>

```c
// a pie chart
dgx_fill_sector(scr, cx, cy, r, r, 0, 100, red);
dgx_fill_sector(scr, cx, cy, r, r, 100, 190, green);
dgx_fill_sector(scr, cx, cy, r, r, 190, 360, blue);
dgx_draw_ellipse(scr, cx, cy, r, r, white);     // the outline

// a Wi-Fi icon: a dot and three quarter-turn arcs, pen 3 pixels wide
dgx_fill_circle(scr, cx, cy, 2, white);
for (int i = 1; i <= 3; ++i) dgx_draw_arc(scr, cx, cy, i * 9, i * 9, 45, 135, 3, white);
```

Пример: [examples/figures_scroll_demo](https://github.com/jef-sure/esp32-component-dgx/tree/main/examples/figures_scroll_demo).

### График

Линия через список точек, нарисованная пером заданной толщины. Все стыки
круглые, поэтому на поворотах у линии нет зазубрин.

```c
// 48 readings, 6 pixels apart, by a pen 3 pixels wide
static dgx_point_2d_t graph[48];
for (int i = 0; i < 48; ++i) graph[i] = (dgx_point_2d_t){.x = 10 + i * 6, .y = 200 - reading[i]};
dgx_draw_polyline(scr, graph, 48, 3, ink);
```

`DGX_PEN_SOFT | 3` даёт линии мягкий край, как и кривой, см.
[Рукописный текст](#рукописный-текст). Замкнутый контур — это список,
последняя точка которого повторяет первую.

На цветном экране мягкая, плавная или полупрозрачная линия рисуется
вызовом `dgx_draw_polyline_with()`, точки которого задаются в шестнадцатых
долях пикселя. Для значений графика `DGX_POLYLINE_MONOTONE` проводит через
них плавную кривую и не показывает пиков, которых в значениях нет:

```c
static dgx_point_2d_t graph[48];
for (int i = 0; i < 48; ++i) graph[i] = (dgx_point_2d_t){.x = (10 + i * 6) * DGX_SUBPIXEL, .y = (200 - reading[i]) * DGX_SUBPIXEL};
dgx_polyline_t line = {.points = graph, .count = 48, .width = 5 * DGX_SUBPIXEL / 2, .way = DGX_POLYLINE_MONOTONE,
                       .paint = {.color = ink, .flags = DGX_PAINT_SOFT}};
dgx_draw_polyline_with(scr, &line);
```

Пример: [examples/soft_shapes_demo](https://github.com/jef-sure/esp32-component-dgx/tree/main/examples/soft_shapes_demo), сцена CHART.

### График с осями

График рисует в своём поле массивы значений самой программы: линии, плавные
кривые или столбцы, сетку, оси с подписями. Шкалы находятся по значениям, с
круглым шагом, и линии сетки и деления осей стоят на одних и тех же шагах.
Температура, которая хранится в десятых долях градуса, пишется в градусах
через `decimals`.

<picture>
  <source media="(prefers-color-scheme: dark)" srcset="https://raw.githubusercontent.com/jef-sure/esp32-component-dgx/main/docs/images/chart-dark.png">
  <img src="https://raw.githubusercontent.com/jef-sure/esp32-component-dgx/main/docs/images/chart-light.png" width="700" alt="График суток: температура плавной кривой над закрашенной областью, осадки столбцами на своей шкале, три оси; кольцо из долей">
</picture>

```c
// 48 half hours: the temperature and the rain in tenths, the rain on a scale of its own
static int32_t temperature[48], rain[48];
dgx_chart_series_t series[] = {{.values = rain, .kind = DGX_CHART_BARS, .flags = DGX_CHART_RIGHT, .paint = {.color = blue}},
                               {.values = temperature, .kind = DGX_CHART_CURVE, .width = 2 * DGX_SUBPIXEL, .flags = DGX_CHART_AREA,
                                .paint = {.color = orange, .flags = DGX_PAINT_SOFT},
                                .area = {.color = orange, .opacity = 80, .flags = DGX_PAINT_OPACITY}}};
dgx_chart_t chart = {.x = 40, .y = 10, .w = 240, .h = 140, .series = series, .series_count = 2, .count = 48,
                     .paper = paper, .grid = gray, .flags = DGX_CHART_GRID, .grid_x = 6};
dgx_chart_draw(scr, &chart);

const dgx_font_context_t small = {.scr = scr, .font = &LiberationSansRegular12, .color = gray};
dgx_chart_axis_t left = {.side = DGX_CHART_AXIS_LEFT, .color = gray, .tick = 3, .gap = 2, .text = &small, .decimals = 1, .unit = "°"};
dgx_chart_axis_draw(scr, &chart, &left);
```

График, который продолжается, принимает по значению на каждый ряд за раз и
рисует только то, что они меняют: при `DGX_CHART_SHIFT` значения сдвигаются
влево, при `DGX_CHART_SWEEP` новое занимает место самого старого и ничего не
сдвигается — так удобно рисовать на дисплее за шиной, который нельзя
прочитать.

```c
chart.mode = DGX_CHART_SWEEP;
int32_t now[] = {rain_now, temperature_now};
dgx_chart_push(scr, &chart, now, NULL);
```

`dgx_chart_pie_draw()` рисует круговую диаграмму или кольцо из долей по
значениям. Мягкие линии смешиваются с тем, что под ними, там, где экран можно
прочитать: на дисплее за шиной рисуйте график на виртуальном экране его
размера, как это делает пример.

Пример: [examples/chart_demo](https://github.com/jef-sure/esp32-component-dgx/tree/main/examples/chart_demo). Подробности: [справочник API, «Графики»](https://github.com/jef-sure/esp32-component-dgx/blob/main/docs/api-ru.md#графики).

### Круг с мягким краем

Залитый круг берёт мягкий край пера: добавьте `DGX_PEN_SOFT` к его радиусу.
Край смешивается с тем, что под ним, по той доле каждого пикселя, которую
закрывает круг, так что пиксель должен быть количеством чернил: рисуйте на
8-битном виртуальном экране и отправляйте его на дисплей через таблицу
цветов от бумаги к чернилам.

<picture>
  <source media="(prefers-color-scheme: dark)" srcset="https://raw.githubusercontent.com/jef-sure/esp32-component-dgx/main/docs/images/soft-circle-dark.png">
  <img src="https://raw.githubusercontent.com/jef-sure/esp32-component-dgx/main/docs/images/soft-circle-light.png" width="575" alt="Жёсткие круги поверх мягких, мягкие круги, закрывающие друг друга на серой бумаге, и жёсткий и мягкий круг вчетверо крупнее">
</picture>

```c
dgx_screen_t   *band = dgx_vscreen_init(320, 60, 8, DgxScreenRGB);
static uint16_t lut[256];
dgx_lut_gradient(lut, 0, 256, 0x102040, 0xffc800);           // from the paper to the ink, as 0xRRGGBB

dgx_fill_rectangle(band, 0, 0, band->width, band->height, 0);  // paper
dgx_fill_circle(band, 30, 30, DGX_PEN_SOFT | 20, 255);        // a circle of ink
dgx_fill_circle(band, 50, 30, DGX_PEN_SOFT | 12, 0);          // ink 0: a circle of paper over it
dgx_vscreen8_to_screen16(lcd, 0, 100, band, lut, 0);
```

Круг закрывает то, что под ним, как и жёсткий.
`DGX_PEN_SOFT | DGX_PEN_MAX | r` вместо этого оставляет большее из
количеств чернил, как перо, и тогда байт в байт совпадает с точкой пера. На
любом другом экране круг рисуется жёстким. Подробно:
[Мягкий круг](https://github.com/jef-sure/esp32-component-dgx/blob/main/docs/pen-ru.md#мягкий-круг)
в docs/pen-ru.md; вызов: [Примитивы рисования](https://github.com/jef-sure/esp32-component-dgx/blob/main/docs/api-ru.md#примитивы-рисования).
На цветном экране круг с мягким краем — это `dgx_fill_ellipse_with()`, см.
следующий рецепт.

### Фигуры с градиентами, полупрозрачные, между пикселями

Кольца, клинья, эллипсы, прямоугольники со скруглёнными углами,
многоугольники и линии через точки принимают положение в шестнадцатых
долях пикселя и заливку: один цвет или градиент, непрозрачную или
полупрозрачную, с жёсткими или мягкими краями. Рисуются они на любом
экране.

```c
// a card: a rectangle with round corners, darker to the bottom, a little translucent
dgx_round_rectangle_t card = {.x = 20 * DGX_SUBPIXEL, .y = 40 * DGX_SUBPIXEL, .w = 200 * DGX_SUBPIXEL, .h = 80 * DGX_SUBPIXEL,
                              .r = 12 * DGX_SUBPIXEL,
                              .paint = {.color = light, .color2 = dark, .gx = {0, 0}, .gy = {40 * DGX_SUBPIXEL, 120 * DGX_SUBPIXEL},
                                        .opacity = 200, .flags = DGX_PAINT_SOFT | DGX_PAINT_LINEAR | DGX_PAINT_OPACITY}};
dgx_fill_round_rectangle_with(scr, &card);

// a dot that moves by a tenth of a pixel a frame
dgx_ellipse_t dot = {.x = lroundf(px * DGX_SUBPIXEL), .y = lroundf(py * DGX_SUBPIXEL), .rx = 3 * DGX_SUBPIXEL, .ry = 3 * DGX_SUBPIXEL,
                     .paint = {.color = white, .flags = DGX_PAINT_SOFT}};
dgx_fill_ellipse_with(scr, &dot);

// a star of five points in one stroke, its middle filled too
static const dgx_point_2d_t star[5] = {{1600, 320}, {2240, 2300}, {560, 1080}, {2640, 1080}, {960, 2300}};
dgx_polygon_t p = {.points = star, .count = 5, .paint = {.color = gold, .flags = DGX_PAINT_SOFT}};
dgx_fill_polygon_with(scr, &p);
```

Мягкие края и полупрозрачная заливка смешиваются с тем, что есть на
экране, там, где его можно прочитать; на дисплее за шиной задайте
`DGX_PAINT_PAPER` и цвет под фигурой в `paper`. Непрозрачному градиенту
ничего под ним не нужно. Фигура, сдвинутая на целые пиксели, даёт те же
пиксели, так что её можно рисовать полосами строк. Правила и скорость:
[Фигуры между пикселями](https://github.com/jef-sure/esp32-component-dgx/blob/main/docs/api-ru.md#фигуры-между-пикселями).
Пример: [examples/soft_shapes_demo](https://github.com/jef-sure/esp32-component-dgx/tree/main/examples/soft_shapes_demo) рисует каждую фигуру с жёсткими
и с мягкими краями рядом, на круглом AMOLED.

### Прокрутка текста

`dgx_scroll()` сдвигает содержимое прямоугольника и закрашивает
освободившуюся полосу. Обычно прокручивают виртуальный экран и отправляют
его на дисплей:

```c
// a terminal: everything moves up by one line, the new line is drawn at the bottom
dgx_scroll(page, 0, 0, page->width, page->height, 0, -line_height, paper);
const dgx_font_context_t line = {.scr = page, .font = font, .color = ink};
dgx_font_draw(&line, 4, page->height - 4, text);
dgx_vscreen_to_screen(lcd, 0, 0, page, 0);
```

Некоторые дисплеи можно прокручивать прямо, без виртуального экрана: ILI9341
прокручивается своим железом вдоль длинной стороны панели, ST77916 — вдоль
оси y экрана в вертикальном положении, а дисплей MIPI-DSI прокручивается в
своём кадровом буфере. Вызов тот же; он возвращает `ESP_OK` или
`ESP_ERR_NOT_SUPPORTED`, если дисплей так прокрутить не может:

```c
// an ILI9341 in portrait: the rows below a 24-row header move up, the header stays
dgx_scroll(lcd, 0, 24, lcd->width, lcd->height - 24, 0, -line_height, paper);
```

На такой панели сдвиг стоит своих команд и закраски освободившейся полосы.
Когда новая строка или столбец всё равно рисуется сразу после сдвига,
берите `dgx_scroll_no_fill()`: тот же сдвиг без закраски, и на панели это
одни команды.

Если дисплей так не умеет, виртуальный экран работает всегда: прокрутите
его, как выше, и отправьте на дисплей. Отправить его можно в любой
ориентации, так что текст прокручивается в нужную сторону, как бы ни была
установлена панель:

```c
dgx_vscreen_to_screen(lcd, 0, 0, page, DGX_VSCREEN_ORIENTED(DgxOutputRotate90CW));
```

Пример: [examples/figures_scroll_demo](https://github.com/jef-sure/esp32-component-dgx/tree/main/examples/figures_scroll_demo), терминал и
график на дисплеях обоих видов. Правила — в разделе
[Примитивы рисования](https://github.com/jef-sure/esp32-component-dgx/blob/main/docs/api-ru.md#примитивы-рисования).

### Картинка любого размера под любым углом

Картинка рисуется один раз в виртуальный экран, а потом ставится на дисплей
в любом размере и на любые четыре угла.

```c
// the texture: the same color depth as the screen it goes to
dgx_screen_t *tex = dgx_vscreen_init(64, 24, 16, DgxScreenRGB);
dgx_fill_rectangle(tex, 0, 0, tex->width, tex->height, DGX_NAVY(dgx_rgb_to_16));
const dgx_font_context_t label = {.scr = tex, .font = &LiberationSansRegular12, .color = DGX_WHITE(dgx_rgb_to_16)};
dgx_font_draw(&label, 6, 17, "DGX");

// three times larger
dgx_draw_texture_rect(scr, 10, 10, 192, 72, tex, 0, 0, tex->width, tex->height);

// onto four corners: top-left, top-right, bottom-right, bottom-left
const dgx_point_2d_t card[4] = {{40, 110}, {200, 100}, {220, 170}, {20, 180}};
dgx_draw_texture_quad(scr, card, tex, 0, 0, tex->width, tex->height);

// mirrored: swap the left and the right corners
const dgx_point_2d_t mirrored[4] = {{237, 10}, {174, 10}, {174, 33}, {237, 33}};
dgx_draw_texture_quad(scr, mirrored, tex, 0, 0, tex->width, tex->height);
```

Чтобы повернуть или анимировать картинку, четыре угла пересчитывают на
каждый кадр. Четырёхугольник должен быть выпуклым, иначе вызов отказывает с
`ESP_ERR_INVALID_ARG`; отображение аффинное, без перспективы.
Увеличение в целое число раз, поворот на четверть оборота или зеркальное
отражение флаги передачи делают точно так же, пиксель в пиксель, быстрее и
со сглаживанием: см. [Увеличенная пиксельная графика](#увеличенная-пиксельная-графика).

Для движения медленнее пикселя за кадр `dgx_draw_texture_quad_with()`
принимает углы в шестнадцатых долях пикселя, смешивает четыре тексела вокруг
каждой точки и делает края мягкими; четырёхугольник, который не
параллелограмм, он отображает с перспективой:

```c
// x[], y[]: the corners as floats, top-left, top-right, bottom-right, bottom-left
dgx_texture_quad_t q = {.texture = tex, .tw = tex->width, .th = tex->height,
                        .flags = DGX_TEXTURE_BILINEAR | DGX_TEXTURE_SOFT};
for (int i = 0; i < 4; ++i) q.x[i] = lroundf(x[i] * DGX_SUBPIXEL), q.y[i] = lroundf(y[i] * DGX_SUBPIXEL);
dgx_draw_texture_quad_with(scr, &q);
```

Текстура у него может быть и 8-битной — индексы в `lut` с непрозрачностью
каждого в `alpha`: спрайт с прозрачными частями. `alpha_map`, 8-битный
виртуальный экран размером с текстуру, даёт каждому текселу свою
непрозрачность, для текстуры любой из двух глубин: например, картинка,
которая к краям тает.
Мягкие края и прозрачные части смешиваются с тем, что есть на экране; на
дисплее за шиной, который прочитать нельзя, задайте `DGX_TEXTURE_PAPER` и
цвет под картинкой в `paper`. Правила и скорость:
[Примитивы рисования](https://github.com/jef-sure/esp32-component-dgx/blob/main/docs/api-ru.md#примитивы-рисования).
Примеры: [examples/texture_demo](https://github.com/jef-sure/esp32-component-dgx/tree/main/examples/texture_demo) масштабирует, вращает и
раскачивает карточку (`card_corners()`),
[examples/flip_clock_demo](https://github.com/jef-sure/esp32-component-dgx/tree/main/examples/flip_clock_demo) переворачивает карточки
перекидных часов, тень на них даёт таблица цветов, а
[examples/soft_shapes_demo](https://github.com/jef-sure/esp32-component-dgx/tree/main/examples/soft_shapes_demo) поворачивает карточку
через `dgx_draw_texture_quad()` рядом с `dgx_draw_texture_quad_with()`,
растворяет карточку по карте прозрачности и двигает линзы из 8-битной
текстуры с прозрачными частями.

### Увеличенная пиксельная графика

<picture>
  <source media="(prefers-color-scheme: dark)" srcset="https://raw.githubusercontent.com/jef-sure/esp32-component-dgx/main/docs/images/pixel-scale-dark.png">
  <img src="https://raw.githubusercontent.com/jef-sure/esp32-component-dgx/main/docs/images/pixel-scale-light.png" width="640" alt="Маленькая картинка втрое крупнее: квадратами, Scale3x и Scale3xSFX">
</picture>

Виртуальный экран можно поставить на экран больше его самого: каждый пиксель
становится квадратом в 2, 3 и больше пикселей, или картинка сглаживается
при увеличении в 2, 3 и 4 раза, и ступеньки наклонного края заполняются. Те
же флаги поворачивают картинку на четверть оборота или отражают её и
пропускают её пиксели со значением 0, при любой передаче:

```c
// a 160x120 frame of 8-bit indices on a 320x240 display, smoothed
dgx_vscreen8_to_screen16(lcd, 0, 0, frame, lut, DGX_VSCREEN_SCALE(2) | DGX_VSCREEN_SMOOTH);

// a 16-bit sprite into the 16-bit virtual screen of a scene:
// three times larger, mirrored, its pixels of value 0 left out
dgx_vscreen_to_screen(scene, x, y, sprite,
                      DGX_VSCREEN_SCALE(3) | DGX_VSCREEN_SMOOTH_SFX |
                      DGX_VSCREEN_ORIENTED(DgxOutputMirrorX) | DGX_VSCREEN_TRANSPARENT);
```

`DGX_VSCREEN_SMOOTH` — это Scale2x при 2, Scale3x при 3 и дважды Scale2x при
4: угол, где сходятся два равных соседа, берёт их пиксель. Пиксели равны,
когда равны их значения — индексы, а не цвета, которые им даёт таблица.
`DGX_VSCREEN_SMOOTH_SFX` — это Scale2xSFX и Scale3xSFX: тонкая диагональная
линия остаётся тонкой там, где Scale2x даёт ей утолщения, а края под 45
градусов при 3 выходят ровными; он смотрит на больше соседей и тратит
больше работы на пиксель. Область сглаживается так же, как вся картинка,
так что кадр можно отправлять по изменённым частям. Спрайт с прозрачными
пикселями ставьте в сцену в ОЗУ, а не прямо на дисплей за шиной: тот
принимает прозрачную картинку отрезками пикселей, каждый в своё окно. Любой
другой размер или угол — это четырёхугольник с текстурой, см.
[Картинка любого размера под любым углом](#картинка-любого-размера-под-любым-углом).
Пример: [examples/pixel_scale_demo](https://github.com/jef-sure/esp32-component-dgx/tree/main/examples/pixel_scale_demo) показывает все
способы по очереди, со временем каждого.

### Спрайт или значок из flash

Небольшие картинки хранят во flash индексными пикселями в 1, 4 или 8 бит и
рисуют в 8-битный виртуальный экран, который потом показывают через
таблицу цветов (LUT). Значение пикселя 0 прозрачно. 4-битная картинка берёт
цвета из карты на 15 индексов, так что для тех же данных в других цветах
нужна только другая карта.

```c
#include "dgx_image.h"

// a gem of 4 x 3 pixels of 4 bits, two pixels a byte, the left one in the high half
static const uint8_t gem_data[] = {0x01, 0x10, 0x12, 0x21, 0x01, 0x10};
static const dgx_image_t gem = {
    .width = 4, .height = 3,
    .origin_x = 0, .origin_y = 1, // the pixel put at (x, y)
    .format = DGX_IMAGE_4BPP, .data = gem_data,
};

static const uint8_t red[15] = {10, 11};   // value 1 -> index 10, value 2 -> 11
dgx_image_blit(frame, 100, 50, &gem, &(dgx_image_blit_t){.map = red});

// mirrored around its origin, and only inside a rectangle of the frame
dgx_image_blit(frame, 100, 80, &gem, &(dgx_image_blit_t){
    .map = red, .orientation = DgxOutputMirrorX,
    .flags = DGX_IMAGE_CLIP, .clip_x = 0, .clip_y = 0, .clip_w = 120, .clip_h = 240,
});

// every visible pixel in one color: a shadow or a flash
dgx_image_blit(frame, 102, 52, &gem, &(dgx_image_blit_t){.flags = DGX_IMAGE_SILHOUETTE, .color = 1});

dgx_vscreen8_to_screen16(lcd, 0, 0, frame, lut, 0);
```

Картинка отражается и поворачивается вокруг своей точки привязки, так что
развернувшийся спрайт остаётся на месте. 1-битная картинка рисуется цветом
`color`; 8-битная берёт свои значения как индексы или через карту на 255. Карта
читается целиком, сколько бы цветов ни было в картинке, поэтому в массиве
должно быть 15 или 255 байт. В отличие от `dgx_vscreen_to_screen()`, источник
здесь — постоянные данные, а не экран, он обрезается и его можно
перекрасить; с отражением или без стоит он одинаково.
Пример: [examples/sprite_palette_demo](https://github.com/jef-sure/esp32-component-dgx/tree/main/examples/sprite_palette_demo).

### Значок или логотип прямо на дисплее

Картинке в одном цвете виртуальный экран не нужен. `dgx_image_blit()`
ставит 1-битную картинку или силуэт любой другой на любой экран цветом
этого экрана; её нулевые биты оставляют экран как был или с
`DGX_IMAGE_OPAQUE` получают свой цвет, и тогда значок уходит целиком,
каждый пиксель один раз: значок, нарисованный заново на своём месте, не
мигает.

```c
#include "dgx_image.h"

// 16 rows of 2 bytes, the left pixel in the high bit
static const uint8_t bell_bits[32] = { /* ... */ };
static const dgx_image_t bell = {.width = 16, .height = 16, .format = DGX_IMAGE_1BPP, .data = bell_bits};
dgx_image_blit(lcd, 100, 20, &bell, &(dgx_image_blit_t){.color = DGX_GOLD(dgx_rgb_to_16)});
// on a box of its own: the zero bits black
dgx_image_blit(lcd, 120, 20, &bell, &(dgx_image_blit_t){.flags = DGX_IMAGE_OPAQUE, .color = DGX_GOLD(dgx_rgb_to_16), .bg = 0});
```

Картинка в цветах дисплея тоже остаётся во flash: сделайте виртуальный
экран поверх её байтов и ставьте его на дисплей, как любой другой, с любыми
флагами передачи.

```c
#include "dgx_vscreen.h"

// RGB565, two bytes a pixel, the high byte first
static const uint8_t logo[120 * 40 * 2] = { /* ... */ };
dgx_screen_t *picture = dgx_vscreen_from_array((void *)logo, 120, 40, 16, DgxScreenRGB);
dgx_vscreen_to_screen(lcd, 10, 10, picture, 0);
```

Такой экран только читается: рисовать на нём нельзя. Подробно:
[Картинка из flash](https://github.com/jef-sure/esp32-component-dgx/blob/main/docs/api-ru.md#картинка-из-flash).

### Картинки из файлов PNG

Массивы двух рецептов выше не обязательно писать руками. Запрос в
`CMakeLists.txt` при сборке программы делает из набора файлов PNG один файл
байтов, `.dgxi`, в любой глубине виртуального экрана и вкладывает его в
прошивку по адресу, кратному 4; программа читает картинки прямо там.

```cmake
dgx_image_need(wifi PNG art/wifi0.png art/wifi1.png art/wifi2.png BITS 4 MASK)  # three states of a soft icon
dgx_image_need(logo PNG art/logo.png BITS 16)                                   # RGB565 and its transparency
dgx_image_need(bell SVG art/bell.svg SIZE 6mm 0 BITS 8 MASK)                    # an SVG 6 mm wide, soft edges
```

```c
#include "dgx_assets.h"
#include "dgx_image_file.h"

dgx_image_file_t wifi, file;
dgx_image_t      icon, logo;
dgx_image_file_open(dgx_asset_wifi, dgx_asset_wifi_size, &wifi);
dgx_image_file_image(&wifi, state, &icon);
/* soft edges mixed with the paper: the icon is written whole and does not blink */
dgx_image_blit(lcd, 10, 10, &icon, &(dgx_image_blit_t){
    .flags = DGX_IMAGE_SILHOUETTE | DGX_IMAGE_SOFT | DGX_IMAGE_OPAQUE, .color = DGX_WHITE(dgx_rgb_to_16), .bg = 0});

dgx_image_file_open(dgx_asset_logo, dgx_asset_logo_size, &file);
dgx_image_file_image(&file, 0, &logo);
dgx_image_blit(lcd, 40, 10, &logo, &(dgx_image_blit_t){.flags = DGX_IMAGE_SOFT | DGX_IMAGE_OPAQUE, .bg = 0});
```

Маска хранит, какую долю каждого пикселя закрывает один цвет: это значок с
мягкими краями любого цвета. Индексная картинка в 1, 4 или 8 бит хранит
цвета своего PNG в палитре; картинка из пикселей хранит прозрачные места
своего PNG плоскостью непрозрачности. Мягкие края смешиваются с тем, что под
ними, там, где экран можно прочитать, а на дисплее за шиной — с бумагой.
SVG рисует resvg в размере из запроса, а размер считается как у шрифта: в
точках кадра, миллиметрах или доле дисплея. Цвета, запросы в отдельном файле, шрифты, вложенные так же, файл из файловой
системы:
[Картинки из PNG](https://github.com/jef-sure/esp32-component-dgx/blob/main/docs/pictures-ru.md).

### Картинка JPEG

JPEG рисуется как есть, из памяти или с чтением по частям, и декодируется
блоками прямо на экран: фотография больше памяти чипа попадает на дисплей,
уменьшаясь при декодировании. Декодируется только та часть картинки,
которую показывает экран. Вызовам нужна `CONFIG_DGX_ENABLE_VSCREEN`.

```c
#include "dgx_jpeg.h"

/* embedded by EMBED_FILES photo.jpg in main/CMakeLists.txt */
extern const uint8_t photo[] asm("_binary_photo_jpg_start"), photo_end[] asm("_binary_photo_jpg_end");
dgx_jpeg_draw(lcd, 0, 0, &(dgx_jpeg_t){.data = photo, .size = (size_t)(photo_end - photo)}, 0);

/* a photo of 1280x960 on a card, a quarter as large: never whole in memory */
static size_t read_file(void *file, void *to, size_t len)
{
    if (to) return fread(to, 1, len, file);
    return fseek(file, (long)len, SEEK_CUR) == 0 ? len : 0; /* what is skipped */
}
FILE *f = fopen("/sd/photo.jpg", "rb");
dgx_jpeg_draw(lcd, 0, 0, &(dgx_jpeg_t){.read = read_file, .user_data = f, .reduce = 4}, 0);
fclose(f);

/* half as large and shown twice as large, or turned, as any virtual screen */
dgx_jpeg_draw(lcd, 0, 0, &(dgx_jpeg_t){.data = photo, .size = (size_t)(photo_end - photo), .reduce = 2}, DGX_VSCREEN_SCALE(2));
```

ESP32-P4 декодирует картинку своим железом, а чип с двумя процессорами —
на обоих. Декодеры, сколько памяти они берут, время:
[Картинки JPEG](https://github.com/jef-sure/esp32-component-dgx/blob/main/docs/api-ru.md#картинки-jpeg).
[examples/jpeg_demo](https://github.com/jef-sure/esp32-component-dgx/tree/main/examples/jpeg_demo)
рисует их на CYD.

### Файлы в отдельном разделе flash (romfs)

Картинки, шрифты, тексты и скрипты на Tcl можно держать не в прошивке, а в
пакете: это один файл, образ romfs, который сборка делает из каталога и
записывает в свой раздел flash. Новую картинку или исправленный текст тогда
записывают без программы, а программа по-прежнему читает их на месте, без
копии в ОЗУ.

```
# partitions.csv
res,      data, undefined, ,       1M
```

```cmake
dgx_image_need(wifi PNG art/wifi.png BITS 1 ROMFS res)          # в пакет, а не в прошивку
dgx_romfs_create_partition_image(res ../res FLASH_IN_PROJECT)   # файлы из res/ и эта картинка
```

```c
#include "dgx_assets.h"
#include "dgx_image_file.h"
#include "dgx_romfs.h"

static dgx_romfs_t      res;
static dgx_image_file_t wifi;
dgx_romfs_file_t        file;
ESP_ERROR_CHECK(dgx_romfs_open_partition("res", &res));
if (dgx_romfs_find(&res, DGX_ROMFS_wifi, &file) == ESP_OK)
    dgx_image_file_open(dgx_romfs_data(&res, &file), file.size, &wifi);
if (dgx_romfs_find(&res, "texts/help.txt", &file) == ESP_OK)
    show_help(dgx_romfs_data(&res, &file), file.size);   /* функция программы; нуля в конце текста нет */
```

```sh
idf.py flash        # программа и пакет
idf.py res-flash    # только пакет
```

У пакета есть контрольная сумма и, если её задать, версия. Пакет цел, только
если `dgx_romfs_verify()` вернула `ESP_OK`, а по версии, `dgx_romfs_version()`,
программа узнаёт пакет, сделанный для другой её версии.
Те же вызовы открывают пакет на карте SD, а в программе, собранной для
компьютера, — из файла. `dgx_romfs_install()` записывает пакет с карты в раздел,
так что программа обновляет его сама:
[Пакет файлов в отдельном разделе flash](https://github.com/jef-sure/esp32-component-dgx/blob/main/docs/romfs-ru.md).
Примеры, оба для CYD: [examples/romfs_demo](https://github.com/jef-sure/esp32-component-dgx/tree/main/examples/romfs_demo) —
скрипт на Tcl, его шрифт, значок и текст в пакете, и
[examples/tcl_panel](https://github.com/jef-sure/esp32-component-dgx/tree/main/examples/tcl_panel),
который берёт такие пакеты с карты SD. `idf.py res-kit` делает архив, с которым
пакеты для программы собирают без ESP-IDF:
[Набор для сборки пакетов](https://github.com/jef-sure/esp32-component-dgx/blob/main/docs/romfs-ru.md#набор-для-сборки-пакетов).

### Палитра, затухание и вспышка

8-битный виртуальный экран хранит индексы; его таблица из 256 цветов RGB565
нужна только тогда, когда кадр уходит на дисплей. Стоит поменять таблицу, и
весь кадр меняет цвет без перерисовки хотя бы одного пикселя. Таблицу
заполняет `dgx_lut.h`:

```c
#include "dgx_bits.h"   // dgx_rgb_to_24()
#include "dgx_colors.h" // DGX_SKYBLUE()
#include "dgx_lut.h"

static uint16_t lut[256];
// the palette kept as RGB888, here in flash: entry k goes to lut[16 + k]
static const uint8_t level[3][3] = {{20, 20, 40}, {90, 60, 30}, {200, 180, 120}};

dgx_lut_gradient(lut, 0, 16, 0x000000, DGX_SKYBLUE(dgx_rgb_to_24)); // a ramp in 0..15
dgx_lut_from_rgb(lut, 16, 3, level);                               // the palette in 16..18
dgx_vscreen8_to_screen16(lcd, 0, 0, frame, lut, 0);

// fade the palette to black in 16 steps: each step is mixed from RGB888 again
for (int step = 1; step <= 16; ++step) {
    dgx_lut_mix_color(lut, 16, 3, level, 0x000000, (uint8_t)(step * 255 / 16));
    dgx_vscreen8_to_screen16(lcd, 0, 0, frame, lut, 0);
}

// a flash: halfway to white for one frame, then back
dgx_lut_mix_color(lut, 16, 3, level, 0xffffff, 128);
```

`dgx_lut_mix()` так же смешивает две палитры, чтобы перевести одну в другую.
Цвета каждый раз смешиваются заново из палитры RGB888, так что затухание во
много шагов не накапливает ошибок округления. Цвет, заданный одним числом,
— это `0xRRGGBB`, как его делают `dgx_rgb_to_24()` и
`DGX_*(dgx_rgb_to_24)`. Таблица мягкого пера от бумаги к чернилам —
`dgx_lut_gradient(lut, 0, 256, paper, ink)`.
Пример: [examples/sprite_palette_demo](https://github.com/jef-sure/esp32-component-dgx/tree/main/examples/sprite_palette_demo).

### Плавный переход между двумя картинками

<picture>
  <source media="(prefers-color-scheme: dark)" srcset="https://raw.githubusercontent.com/jef-sure/esp32-component-dgx/main/docs/images/crossfade-dark.png">
  <img src="https://raw.githubusercontent.com/jef-sure/esp32-component-dgx/main/docs/images/crossfade-light.png" width="632" alt="Пейзаж и картинка из плиток, смешанные при пяти значениях альфы, от одного пейзажа до одних плиток">
</picture>

`DGX_VSCREEN_ALPHA(a)` во флагах передачи смешивает картинку с тем, что под
ней: 255 — одна картинка, как без флага, 128 — пополам, 0 — от неё ничего.
Если менять `a` от кадра к кадру, одна картинка плавно переходит в другую:

```c
// a DSI display reads its frame buffer: the night straight over the day, both in one frame
for (int step = 0; step <= 32; ++step) {
    dgx_screen_batch_begin(lcd);
    dgx_vscreen8_to_screen16(lcd, 0, 0, day, day_lut, DGX_VSCREEN_SCALE(4));
    dgx_vscreen8_to_screen16(lcd, 0, 0, night, night_lut, DGX_VSCREEN_SCALE(4) | DGX_VSCREEN_ALPHA(step * 255 / 32));
    dgx_screen_batch_end(lcd);
}
```

Под картинкой — то, что хранит получатель, там, где его можно прочитать:
память виртуального экрана, кадровый буфер дисплея DSI; какой экран можно
прочитать, говорит `dgx_screen_is_readable()`. Дисплей за SPI, QSPI или
параллельной шиной не читается, и под картинкой там чёрное: тот же флаг на
таком дисплее прямо гасит картинку в чёрное и проявляет её из чёрного. Для
плавного перехода на нём сделайте вторую картинку
[слоем наложения](#полупрозрачные-кнопки-поверх-картинки) с альфой кадра, а
первую ставьте под него. Слой подмешивается в картинку по пути, и кадр
занимает столько, сколько шина его передаёт:

```c
// a display behind SPI: the night as the overlay layer, as large as the place it covers; the day put under it
dgx_overlay_set(lcd, night, 0, 0, night_lut, a);
dgx_vscreen8_to_screen16(lcd, 0, 0, day, day_lut, DGX_VSCREEN_SCALE(2));

// a fade to black: nothing to read
dgx_vscreen8_to_screen16(lcd, 0, 0, day, day_lut, DGX_VSCREEN_SCALE(2) | DGX_VSCREEN_ALPHA(a));
```

Слой не увеличивается, и его индекс 0 пуст: вторую картинку рисуйте
размером с место, которое она закрывает, без пикселей с индексом 0. Если на
это уходит слишком много памяти, смешайте обе картинки в 16-битном
виртуальном экране и отправьте его:

```c
dgx_vscreen8_to_screen16(mix, 0, 0, day, day_lut, 0);
dgx_vscreen8_to_screen16(mix, 0, 0, night, night_lut, DGX_VSCREEN_ALPHA(a));
dgx_vscreen_to_screen(lcd, 0, 0, mix, DGX_VSCREEN_SCALE(2));
```

Каждый канал смешивается в 32 шага, как смешивает слой наложения. Флаг
сочетается со всеми остальными: картинка смешивается по мере того, как
ставится, увеличенная, сглаженная, повёрнутая, без пикселей со значением 0.
На дисплее DSI смешивает ускоритель чипа, иногда ошибаясь на ±1 в красном,
зелёном или синем, чего глаз почти не замечает; с `DGX_VSCREEN_EXACT`
смешивает процессор, точно до последнего бита.
Пример: [examples/alpha_demo](https://github.com/jef-sure/esp32-component-dgx/tree/main/examples/alpha_demo).

### Мягкая фигура как штамп

<picture>
  <source media="(prefers-color-scheme: dark)" srcset="https://raw.githubusercontent.com/jef-sure/esp32-component-dgx/main/docs/images/mask-dark.png">
  <img src="https://raw.githubusercontent.com/jef-sure/esp32-component-dgx/main/docs/images/mask-light.png" width="492" alt="Диск с мягким краем и слово DGX, нарисованные один раз количествами чернил, а затем поставленные семь раз поверх пейзажа четырьмя цветами, повёрнутыми, крупнее и бледнее">
</picture>

Фигура рисуется один раз в 8-битный виртуальный экран количествами чернил,
0 — ничего, 255 — полностью, с мягкими краями от мягкого пера или шрифта в 4
бита. Затем `DGX_VSCREEN_MASK` ставит её поверх любой картинки цветом
`lut[255]`, в любом месте, крупнее, повёрнутой и бледнее:

```c
// the shape: a disc with a soft edge and a word in a font of 4 bits, as in "Text with soft edges"
dgx_screen_t *badge = dgx_vscreen_init(72, 36, 8, DgxScreenRGB);
dgx_fill_rectangle(badge, 0, 0, 72, 36, 0);
dgx_fill_circle(badge, 17, 18, DGX_PEN_SOFT | 15, 255);
const dgx_font_context_t word = {.scr = badge, .font = &dgx_font_label, .color = 255};
dgx_font_draw(&word, 37, 24, "DGX");

// its color: only lut[255] counts
static uint16_t gold[256];
gold[255] = DGX_GOLD(dgx_rgb_to_16);

dgx_vscreen8_to_screen16(scene, 8, 8, badge, gold, DGX_VSCREEN_MASK);
// twice as large, a quarter turned, at 110 of 255
dgx_vscreen8_to_screen16(scene, 66, 64, badge, gold,
                         DGX_VSCREEN_MASK | DGX_VSCREEN_SCALE(2) |
                         DGX_VSCREEN_ORIENTED(DgxOutputRotate90CW) | DGX_VSCREEN_ALPHA(110));
```

Пиксель фигуры говорит, какая доля цвета ложится на то, что под ним, в 32
шага, умноженная на альфу `DGX_VSCREEN_ALPHA`. Под ним — то, что хранит
получатель в 16 битах: виртуальный экран, как `scene` здесь, или дисплей
DSI; получатель в 24 бита пишет ошибку в журнал и не получает никакой
картинки. На дисплее за шиной, который прочитать нельзя, флаг ничего не
меняет: количества идут через таблицу как цвета. Дайте там таблицу от
бумаги к чернилам, `dgx_lut_gradient(lut, 0, 256, paper, ink)`, с
`DGX_VSCREEN_TRANSPARENT`, чтобы пропустить пиксели без чернил; а поверх
картинки ставьте фигуру в виртуальный экран сцены и отправляйте его.
Пример: [examples/alpha_demo](https://github.com/jef-sure/esp32-component-dgx/tree/main/examples/alpha_demo).

### Полупрозрачные кнопки поверх картинки

<picture>
  <source media="(prefers-color-scheme: dark)" srcset="https://raw.githubusercontent.com/jef-sure/esp32-component-dgx/main/docs/images/overlay-dark.png">
  <img src="https://raw.githubusercontent.com/jef-sure/esp32-component-dgx/main/docs/images/overlay-light.png" width="516" alt="Три кнопки с лёгкой тенью поверх картинки из плиток и колец: слой непрозрачный и весь слой при 150 из 255">
</picture>

У экрана может быть один слой наложения: 8-битный виртуальный экран,
который лежит поверх части экрана, со своими цветами и одной прозрачностью
на всех, от которой каждый цвет может взять свою долю. Индекс 0 пуст. Всё,
что идёт на экран из виртуального экрана, по пути смешивается со слоем, так
что картинка просвечивает сквозь кнопки.

```c
dgx_screen_t *buttons = dgx_vscreen_init(1280, 800, 8, DgxScreenRGB);
dgx_fill_circle(buttons, 120, 680, 60, 1);                  // index 1
dgx_overlay_set(display, buttons, 0, 0, button_lut, 160);    // 160 of 255: mostly the button
static uint8_t shares[256];
memset(shares, 255, sizeof(shares));
shares[2] = 96;                                              // index 2, the shadow of a button, fainter
dgx_overlay_set_alphas(display, shares);

// every frame: the places the layer changed are put again from the picture, a 320x200 frame shown x4 at (0, 0)
int x, y, w, h;
if (dgx_overlay_take_dirty(display, &x, &y, &w, &h)) {
    const int sx = x / 4, sy = y / 4;   // the pixels of the frame that cover the place
    dgx_vscreen8_region_to_screen16(display, 4 * sx, 4 * sy, frame, sx, sy, (x + w + 3) / 4 - sx, (y + h + 3) / 4 - sy, lut,
                                    DGX_VSCREEN_SCALE(4) | DGX_VSCREEN_SMOOTH);
}
```

Экран не может сам перерисовать то, что лежит под кнопкой, поэтому
рисование в слой, его сдвиг или снятие только отмечают место, а заново
ставит это место тот, кто владеет картинкой. Линии, тексты и заливки,
нарисованные прямо на экране, со слоем не смешиваются. Рисование в слой и
вывод на экран делает одна задача.

Слой виден только там, куда ставится картинка, поэтому картинка меньше
экрана отрежет, например, геймпад сбоку от неё. Свободное место ставьте из
самого слоя через таблицу одного цвета: на экран идёт этот цвет, а слой
смешивается поверх него, как поверх любой картинки. Делайте это в начале и
тогда, когда `dgx_overlay_take_dirty()` сообщает об изменении в этом месте:

```c
// a 960x600 picture at (32, 0) on a 1024x600 display, the layer as large as the display at (0, 0)
static uint16_t paper[256];   // every index black
dgx_vscreen8_region_to_screen16(display, 0, 0, buttons, 0, 0, 32, 600, paper, 0);
dgx_vscreen8_region_to_screen16(display, 992, 0, buttons, 992, 0, 32, 600, paper, 0);
```

Пример: [examples/alpha_demo](https://github.com/jef-sure/esp32-component-dgx/tree/main/examples/alpha_demo) то проявляет, то
растворяет слой кнопок поверх прокручивающейся картинки.

### Морфинг одного глифа в другой

Глиф превращается в матрицу точек, и точки одного глифа летят на места
точек другого. Собирайте с `CONFIG_DGX_ENABLE_MORPH`.

```c
#include "dgx_morph.h"
#include "dgx_morph_render.h"
#include "dgx_morph_sources.h"

const int cell = 8, margin = cell;      // a dot is 8 pixels; its glow needs a margin around the glyph

// both glyphs as dot matrices on the same grid
dgx_bit_matrix_t *from = dgx_morph_glyph_matrix(font, '1');
dgx_bit_matrix_t *to = dgx_morph_glyph_matrix(font, '8');

// the plan: which dot flies where
dgx_morph_t *morph = dgx_morph_plan(from, to, dgx_morph_from_cells, NULL, NULL);

// a renderer that draws glowing dots into a buffer of its own
const int width = from->width * cell + 2 * margin, height = from->height * cell + 2 * margin;
dgx_morph_glow_t *glow = dgx_morph_glow_create(width, height, cell, scr->color_bits);

// the frames: half a second from the first glyph to the second
const int64_t start = esp_timer_get_time();
float         t;
do {
    t = dgx_ease_progress(start, esp_timer_get_time(), 500000);
    dgx_morph_draw(morph, t, margin, margin, cell, true, dgx_morph_glow_dot, glow);
    dgx_morph_glow_present(glow, t, scr, x, y);
    vTaskDelay(1);
} while (t < 1.0f);

dgx_morph_glow_destroy(&glow);
dgx_morph_destroy(&morph);
dgx_matrix_destroy(&from);
dgx_matrix_destroy(&to);
```

В точечном шрифте, точки которого перечислены в порядке, рассчитанном на
морфинг, как в `CasusDotView`, глиф может превращаться и точка за точкой:
точка i одного глифа летит в точку i другого, а лишние точки того глифа, у
которого их больше, сливаются в его последнюю точку или выходят из неё.
Место и размер такого морфа задаются при рисовании, рисуют его те же
рендереры:

```c
dgx_morph_glyph_t *digit = dgx_morph_glyph_create(&CasusDotView, '0', '2');

// the glyph at (x, y) of the glow's frame, a dot of cell x cell pixels
dgx_morph_glyph_draw(digit, dgx_ease(DGX_EASE_SMOOTHSTEP, t), x, y, cell, dgx_morph_glow_dot, glow);
dgx_morph_glow_present(glow, t, scr, left, top);

dgx_morph_glyph_destroy(&digit);
```

Примеры: [examples/glyph_morph_demo](https://github.com/jef-sure/esp32-component-dgx/tree/main/examples/glyph_morph_demo) (один
большой символ в размер экрана), [examples/morph_demo](https://github.com/jef-sure/esp32-component-dgx/tree/main/examples/morph_demo)
(слова, буква за буквой),
[examples/weather_morph_demo](https://github.com/jef-sure/esp32-component-dgx/tree/main/examples/weather_morph_demo) и
[examples/life_morph_demo](https://github.com/jef-sure/esp32-component-dgx/tree/main/examples/life_morph_demo). Как строится план,
другие рендереры и собственные узоры вместо глифов — в
[docs/morphing-ru.md](https://github.com/jef-sure/esp32-component-dgx/blob/main/docs/morphing-ru.md)
([English](https://github.com/jef-sure/esp32-component-dgx/blob/main/docs/morphing-en.md)).

### Рукописный текст

Рукописный шрифт хранит каждый символ как штрихи пера на сетке. То, как
пишется текст, — его размер, перо и чернила — хранится в контексте,
`dgx_hw_context_t`, который заполняют по именам полей. `scale_x` — число
пикселей на клетку сетки: строка `font0ss` высотой 202 клетки, так что 0.25
даёт строку примерно в 50 пикселей. Толщина пера задаётся в пикселях.

<picture>
  <source media="(prefers-color-scheme: dark)" srcset="https://raw.githubusercontent.com/jef-sure/esp32-component-dgx/main/docs/images/handwriting-dark.png">
  <img src="https://raw.githubusercontent.com/jef-sure/esp32-component-dgx/main/docs/images/handwriting-light.png" width="560" alt="Рукописная строка, готовая и написанная наполовину">
</picture>

```c
#include "dgx_hw_font.h"
#include "fonts/font0ss.h"

// a pen 3 pixels wide, letters joined
dgx_hw_context_t hw = {.scr = scr, .font = &font0ss, .scale_x = 0.25f, .width = 3, .color = color, .joined = true};

// x is the left end of the line, y its base line
dgx_hw_draw(&hw, 10, 80, "Hello, World");
```

Чтобы вписать текст в экран, спросите, сколько клеток сетки он занимает, и
выберите по этому размер; потом спросите, какие пиксели текст закрашивает в
этом размере, с учётом пера, и поставьте их на место. Оба прямоугольника
отсчитываются от начала строки на её базовой линии, поэтому `top`
отрицательный:

```c
// the largest size that fits the width: the pen adds half its width on each side
int left, top, right, bottom;
dgx_hw_text_box(hw.font, text, &left, &top, &right, &bottom);
hw.scale_x = (scr->width - 2 * margin - hw.width) / (float)(right - left + 1);

// the text in the middle of the screen
int x = 0, y = 0, width, height;
if (dgx_hw_bounds(&hw, text, &left, &top, &width, &height)) {
    x = (scr->width - width) / 2 - left;
    y = (scr->height - height) / 2 - top;
}
dgx_hw_draw(&hw, x, y, text);
```

Чтобы текст писался штрих за штрихом, начните письмо и дорисовывайте его с
течением времени. Трудоёмкость — это путь, который прошло перо, в клетках
сетки:

```c
hw.pace = dgx_hw_pace(hw.font, 6);                  // the pen slows down in bends; left out, an even speed
dgx_hw_writing_t writing;
dgx_hw_writing_begin_with(&writing, &hw, x, y, text);

const float   tempo = 1500;                         // grid cells per second
const int64_t start = esp_timer_get_time();
while (!dgx_hw_writing_draw_to(&writing, tempo * (esp_timer_get_time() - start) * 1e-6f)) {
    vTaskDelay(1);
}
```

Для мягкого (сглаженного) края пера задайте `.width = DGX_PEN_SOFT | 3` и
рисуйте в 8-битный виртуальный экран, где `color` — количество чернил до 255;
на дисплей его отправляют через таблицу цветов, которая идёт от цвета бумаги
к цвету чернил.

Примеры: [examples/hw_font_demo](https://github.com/jef-sure/esp32-component-dgx/tree/main/examples/hw_font_demo),
[examples/hw_soft_pen_demo](https://github.com/jef-sure/esp32-component-dgx/tree/main/examples/hw_soft_pen_demo). Подробно:
[docs/handwriting-ru.md](https://github.com/jef-sure/esp32-component-dgx/blob/main/docs/handwriting-ru.md)
([English](https://github.com/jef-sure/esp32-component-dgx/blob/main/docs/handwriting-en.md)).

### Морфинг рукописного текста

Каждый штрих — кривая Безье, поэтому один текст может превратиться в другой.
Каждый кадр — новая картинка: рисуйте его в виртуальный экран и отправляйте
на дисплей.

```c
// the band holds amounts of ink, 0 to 255; lut[] holds the screen colors for them,
// from the paper at 0 to the ink at 255, given as 0xRRGGBB
static uint16_t lut[256];
dgx_lut_gradient(lut, 0, 256, 0xffffff, 0x182478);
dgx_screen_t *band = dgx_vscreen_init(scr->width, 100, 8, DgxScreenRGB);
dgx_hw_morph_t *morph = dgx_hw_morph_create(&font0ss, "hello", "world", true);
const dgx_hw_context_t hw = {.scr = band, .scale_x = 0.4f, .width = 4, .color = 255};

const int64_t start = esp_timer_get_time();
float         t;
do {
    t = dgx_ease_progress(start, esp_timer_get_time(), 1500000);   // 0 .. 1 in 1.5 s
    dgx_fill_rectangle(band, 0, 0, band->width, band->height, 0);
    dgx_hw_morph_draw_with(&hw, 10, 70, morph, dgx_ease(DGX_EASE_SMOOTHSTEP, t));
    dgx_vscreen8_to_screen16(scr, 0, 70, band, lut, 0);
    vTaskDelay(1);
} while (t < 1);

dgx_hw_morph_destroy(&morph);
```

`dgx_hw_morph_text_create()` вместо этого превращает текст буква за буквой,
у каждой буквы свой ход, так что одинаковые буквы стоят на месте: это
нужно, например, часам. Пример: [examples/hw_morph_demo](https://github.com/jef-sure/esp32-component-dgx/tree/main/examples/hw_morph_demo).

### Дисплей MIPI-DSI без разрывов

Попросите два кадровых буфера и складывайте всё, что относится к одной
картинке, в один пакет. Пакет показывается целиком в следующем кадре.

```c
#include "bus/dgx_dsi_esp32.h"
#include "drivers/jd9165.h"

dgx_bus_protocols_t *bus = dgx_dsi_init(0, 2, 750, 3, 2500);
dgx_screen_t *lcd = dgx_jd9165_init(bus, GPIO_NUM_0, GPIO_NUM_23, 16, DgxScreenRGB, DgxDsiTwoFrames);

dgx_screen_batch_begin(lcd);
draw_picture(lcd);
dgx_screen_batch_end(lcd);
```

Пример: [examples/dsi_demo](https://github.com/jef-sure/esp32-component-dgx/tree/main/examples/dsi_demo). Другие режимы обновления,
ровная частота кадров и настройки платы:
[docs/dsi-usage-ru.md](https://github.com/jef-sure/esp32-component-dgx/blob/main/docs/dsi-usage-ru.md)
([English](https://github.com/jef-sure/esp32-component-dgx/blob/main/docs/dsi-usage-en.md)).

### Поворот экрана

Один вызов поворачивает любой дисплей, какой бы ни был у него драйвер: он
задаёт направление x, направление y и то, поменяны ли оси местами, а с ними
ширину и высоту экрана. Для экрана, который не поворачивается, то есть
виртуального, он возвращает `ESP_ERR_NOT_SUPPORTED`.

```c
dgx_screen_orientation(scr, DgxScreenRightLeft, DgxScreenTopBottom, true);   // landscape on a CYD
```

Подсветка, картинка и яркость OLED управляются так же:
`dgx_screen_backlight(scr, on)`, `dgx_screen_display(scr, on)` и
`dgx_screen_brightness(scr, 0..255)`, см.
[Управление дисплеем](https://github.com/jef-sure/esp32-component-dgx/blob/main/docs/api-ru.md#управление-дисплеем).

Виртуальный экран не поворачивают; его ставят на дисплей повёрнутым, с
`DGX_VSCREEN_ORIENTED(o)` среди флагов передачи, см.
[Прокрутка текста](#прокрутка-текста).

См. [Координаты и ориентация](https://github.com/jef-sure/esp32-component-dgx/blob/main/docs/api-ru.md#координаты-и-ориентация).

### Рисование из нескольких задач

Экран работает с одной задачей за раз. Пусть одна задача владеет дисплеем и
рисует, а остальные шлют ей сообщения или готовые виртуальные экраны; или
защищайте каждый пакет своим мьютексом. Оба способа описаны в разделе
[Рисование из нескольких задач](https://github.com/jef-sure/esp32-component-dgx/blob/main/docs/api-ru.md#рисование-из-нескольких-задач).

### Скетч Arduino

DGX — компонент ESP-IDF, а ядро Arduino-ESP32 само по себе слой поверх
ESP-IDF, так что скетч может вызывать оба API в одном файле. Скетч остаётся
обычным — `setup()`, `loop()`, `millis()`, `delay()`, `Serial`, — а проект
вокруг него — это проект ESP-IDF с Arduino в виде компонента, и у DGX
остаётся её настройка в `menuconfig`. Собрать его не могут Arduino IDE и
PlatformIO с одним `framework = arduino`: они берут заранее собранный
ESP-IDF с неизменной конфигурацией и не запускают CMake и Kconfig, которые
приносит DGX. Могут два инструмента:

- **инструменты ESP-IDF**: `idf.py` в командной строке или расширение
  ESP-IDF для VS Code — шаги ниже;
- **PlatformIO** с `framework = espidf, arduino`: та же сборка CMake за
  `platformio.ini` — см. конец раздела.

С инструментами ESP-IDF добавьте обе библиотеки в `main/idf_component.yml`:

```yaml
dependencies:
  espressif/arduino-esp32: "^3.3.0"
  jef-sure/dgx: "*"
```

Arduino нужен тик в 1 мс, а `setup()` и `loop()` оно вызывает из своего
`app_main()`, если включён автостарт. Запишите обе настройки в
`sdkconfig.defaults` вместе с нужными драйверами DGX:

```
CONFIG_FREERTOS_HZ=1000
CONFIG_AUTOSTART_ARDUINO=y
CONFIG_DGX_ENABLE_SPI=y
CONFIG_DGX_ENABLE_SPI_ILI_9341=y
```

Скетч — это `main/main.cpp`, указанный в `main/CMakeLists.txt` как
`idf_component_register(SRCS "main.cpp")`. Заголовки DGX готовы к C++ и
включаются как есть. C++ не превращает `int` в перечисление неявно, поэтому
выводы задаются как `GPIO_NUM_13`, а не `13`. Дисплей CYD — на `SPI2_HOST`;
`SPI` из Arduino остаётся на `SPI3_HOST`, где у CYD карта SD:

```cpp
#include <Arduino.h>
#include "bus/dgx_spi_esp32.h"
#include "drivers/ili9341.h"
#include "dgx_bits.h"
#include "dgx_colors.h"
#include "dgx_draw.h"
#include "dgx_font.h"
#include "fonts/DejaVuSansBook32.h"

static dgx_screen_t      *screen;
static dgx_font_context_t text; // zeros: upright, at the size of the font, no flags

void setup()
{
    dgx_bus_protocols_t *bus = dgx_spi_init(SPI2_HOST, SPI_DMA_CH_AUTO, GPIO_NUM_13, GPIO_NUM_12,
                                            GPIO_NUM_14, GPIO_NUM_15, GPIO_NUM_2, 40 * 1000 * 1000);
    screen = dgx_ili9341_init(bus, GPIO_NUM_NC, GPIO_NUM_21, 16, DgxScreenRGB);
    dgx_fill_rectangle(screen, 0, 0, screen->width, screen->height, DGX_BLACK(dgx_rgb_to_16));
    text.scr   = screen;
    text.font  = &DejaVuSansBook32;
    text.color = DGX_WHITE(dgx_rgb_to_16);
}

void loop()
{
    char line[16];
    snprintf(line, sizeof line, "%lu s", (unsigned long)(millis() / 1000));
    dgx_fill_rectangle(screen, 0, 0, screen->width, 40, DGX_BLACK(dgx_rgb_to_16));
    dgx_font_draw(&text, 10, 34, line);
    delay(1000);
}
```

Общая шина с библиотеками Arduino `SPI`, `SD` и `Wire` и тот же проект,
собранный PlatformIO: [docs/arduino-ru.md](https://github.com/jef-sure/esp32-component-dgx/blob/main/docs/arduino-ru.md)
([English](https://github.com/jef-sure/esp32-component-dgx/blob/main/docs/arduino-en.md)).

Всё остальное в этом README, включая шрифты, сделанные при сборке, работает
в скетче без изменений.

Пример: [examples/arduino_demo](https://github.com/jef-sure/esp32-component-dgx/tree/main/examples/arduino_demo).

### LVGL поверх DGX

[jef-sure/dgx-lvgl](https://components.espressif.com/components/jef-sure/dgx-lvgl)
([исходники](https://github.com/jef-sure/esp32-component-dgx-lvgl)) делает
любой 16-битный экран DGX дисплеем LVGL — на SPI, QSPI, 8-битной
параллельной шине или MIPI-DSI.

### Эффект на компьютере

Эффект можно написать и посмотреть на компьютере, прежде чем он попадёт на
плату. `host/window` ставит окно SDL2 на место дисплея. Экран, который оно
даёт, создаёт `dgx_panel_init()`, как и экран ILI9341, так что всё, что на
нём рисуется, проходит через окно панели и буфер шины так же, как на плате,
а панель сама себя прокручивает, как ILI9341. Различаются только строки,
которые создают экран:

```c
#ifdef DGX_HOST_WINDOW
#include "dgx_host_screen.h"
#include "drivers/dgx_panel.h"
#else
#include "bus/dgx_spi_esp32.h"
#include "drivers/ili9341.h"
#endif

void app_main(void)
{
#ifdef DGX_HOST_WINDOW
    // the glass of the CYD upright, SPI at 40 MHz; the board held turned, as the screen lies on it below
    const dgx_host_screen_options_t cyd = {.turn = 270};
    dgx_screen_t *scr = dgx_host_screen_init(240, 320, 16, &cyd);
    dgx_screen_orientation(scr, DgxScreenRightLeft, DgxScreenTopBottom, true);
#else
    dgx_bus_protocols_t *bus = dgx_spi_init(SPI2_HOST, SPI_DMA_CH_AUTO, 13, 12, 14, 15, 2, 40000000);
    dgx_screen_t *scr = dgx_ili9341_init(bus, GPIO_NUM_NC, 21, 16, DgxScreenRGB);
    dgx_screen_orientation(scr, DgxScreenRightLeft, DgxScreenTopBottom, true);
#endif
    for (;;) {
        // draw a frame of the effect
        vTaskDelay(1);
    }
}
```

Собирает его Makefile рядом с `main/`; в
[examples/morph_demo](https://github.com/jef-sure/esp32-component-dgx/tree/main/examples/morph_demo)
есть такой, его можно скопировать, с объектным файлом на каждый исходник:

```make
include path/to/dgx/host/dgx_host.mk
CPPFLAGS += $(DGX_HOST_CPPFLAGS) $(DGX_HOST_WINDOW_CPPFLAGS)
CFLAGS   += $(DGX_HOST_CFLAGS)
LDLIBS   += $(DGX_HOST_LDLIBS) $(DGX_HOST_WINDOW_LDLIBS)
effect: main/main.c $(DGX_HOST_SRCS) $(DGX_HOST_WINDOW_SRCS)
	$(CC) $(CPPFLAGS) $(CFLAGS) $^ -o $@ $(LDLIBS)
```

Нужны SDL2 (`sdl2-config`) и оболочка без активированного ESP-IDF.
`app_main()` программы работает как на плате, а `esp_timer_get_time()`,
`vTaskDelay()` и `dgx_delay()` идут по настоящему времени; окно
показывается и его события читаются во время ожиданий и пока идут пиксели.
Окно программы, которая никогда не ждёт, всё равно показывается, пока она
шлёт пиксели, — не реже чем раз в 50 мс. Закрытие окна завершает программу. Тиков 1000
в секунду: для платы со 100 тиками, как по умолчанию в ESP-IDF, программу
собирают с `-DCONFIG_FREERTOS_HZ=100`, и `vTaskDelay(1)` тогда ждёт 10 мс.
Задач, очередей и остального ESP-IDF там нет.

Несколько окон для платы с несколькими дисплеями, мышь как палец на
сенсорной панели и клавиатура как кнопки платы, что заголовок окна говорит
о плате, опции, переменные окружения и скрипты, сборка ESP-IDF для цели
linux: [docs/host-window-ru.md](https://github.com/jef-sure/esp32-component-dgx/blob/main/docs/host-window-ru.md)
([English](https://github.com/jef-sure/esp32-component-dgx/blob/main/docs/host-window-en.md)). Пример:
[examples/morph_demo](https://github.com/jef-sure/esp32-component-dgx/tree/main/examples/morph_demo).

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

```c
#include "dgx_assets.h"
#include "dgx_tcl.h"
#include "dgx_tcl_freertos.h"

void app_main(void)
{
    static dgx_tcl_memory_t memory = DGX_TCL_MEMORY_HEAP(16 * 1024);
    static dgx_tcl_t        tcl;
    static dgx_tcl_unit_t   blink;

    dgx_tcl_config_t config = dgx_tcl_config_default(&memory);
    if (dgx_tcl_init(&tcl, &config) != DGX_TCL_OK) return;
    if (dgx_tcl_load(&tcl, dgx_asset_blink, dgx_asset_blink_size, &blink) != DGX_TCL_OK) return;
    if (dgx_tcl_start(&tcl, &blink, 0) != DGX_TCL_OK) return;
    for (;;)
        dgx_tcl_step_wait(&tcl, 1000, -1);
}
```

Скрипт рисует на экранах, которые ему даёт программа. Программа называет
дисплей и шрифты вызовом `dgx_tcl_ref_add()` до запуска скрипта:

```c
#include "dgx_fonts.h"
#include "dgx_tcl_draw.h"

    static dgx_tcl_memory_t pixels = DGX_TCL_MEMORY_HEAP(8 * 1024);
    dgx_tcl_draw_memory(&pixels);   /* пиксели экранов, которые создаёт скрипт */
    dgx_tcl_ref_add(&tcl, "&screen", &dgx_tcl_draw_screen_type, screen);
    dgx_tcl_ref_add(&tcl, "&title", &dgx_tcl_draw_font_type, (void *)&dgx_font_title);
```

Скрипт рисует командами `dgx`:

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
зовут её скрипты: на ESP32 Tcl добавляет 117 КБ flash к прошивке, которая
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
| [romfs_demo](https://github.com/jef-sure/esp32-component-dgx/tree/main/examples/romfs_demo) | CYD | значок, шрифт, текст и скрипт на Tcl в пакете отдельного раздела flash; `idf.py res-flash` обновляет их без программы |
| [tcl_panel](https://github.com/jef-sure/esp32-component-dgx/tree/main/examples/tcl_panel) | CYD | прошивка из двух частей: программа со всеми командами Tcl, которую записывают один раз, и пакет со скриптом и всем, что он показывает; пакет заменяют с карты SD или по кабелю; есть и набор, который собирает такие пакеты без ESP-IDF |
| [st7796s_demo](https://github.com/jef-sure/esp32-component-dgx/tree/main/examples/st7796s_demo) | ESP32 с модулем ST7796S 320x480 на SPI | проверка модуля: именованные цвета и градиенты в 16 и 18 бит на пиксель, восемь положений экрана на панели, время заливки |
| [nv3007_demo](https://github.com/jef-sure/esp32-component-dgx/tree/main/examples/nv3007_demo) | ESP32-C3 с полоской NV3007 2,79" 142x428 на SPI | проверка модуля: именованные цвета и градиенты, восемь положений экрана на панели, время заливки, линии толщиной в один пиксель |
| [ssd1322_demo](https://github.com/jef-sure/esp32-component-dgx/tree/main/examples/ssd1322_demo) | ESP32 с OLED SSD1322 3,12" на 8-битной параллельной шине | 16 оттенков серого, текст двумя шрифтами, линии и круги, серый градиент |
| [ssd1680_demo](https://github.com/jef-sure/esp32-component-dgx/tree/main/examples/ssd1680_demo) | ESP32 с модулем электронной бумаги WeAct Studio 2,9" в чёрном, белом и красном | текст, три цвета и фигуры в альбомной ориентации, восемь положений экрана на панели; время обновления в журнале |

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
  прогноз. В `components/dgx` у них лежит ранняя версия DGX.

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

[Скрипты на Tcl](#скрипты-на-tcl) работают примерно так же быстро, как Lua
5.5.1, и занимают 40 % её ОЗУ. Одиннадцать небольших программ написаны на
обоих языках и скомпилированы на компьютере, оба интерпретатора работали из
flash на ESP32, Waveshare ESP32-S3-Zero и ESP32-P4.

Время программы в миллисекундах, меньше — лучше, и наибольший расход ОЗУ на
ESP32 в КБ вместе с интерпретатором. Время на ESP32 и ESP32-S3 — среднее пяти
сборок с разной раскладкой кода во flash, от которой зависит скорость:

| Задача | ESP32, Tcl | ESP32, Lua | S3, Tcl | S3, Lua | P4, Tcl | P4, Lua | ОЗУ, Tcl | ОЗУ, Lua |
| --- | ---: | ---: | ---: | ---: | ---: | ---: | ---: | ---: |
| `balls` | 9,5 | 7,2 | 5,9 | 5,4 | 2,7 | 2,6 | 5,1 | 12,1 |
| `circles` | 2,7 | 3,2 | 2,3 | 2,7 | 1,1 | 1,5 | 3,2 | 9,9 |
| `heapsort` | 13,0 | 9,0 | 10,2 | 7,5 | 5,4 | 4,0 | 10,6 | 14,0 |
| `levenshtein` | 15,8 | 37,6 | 10,3 | 19,0 | 5,4 | 10,9 | 5,5 | 24,4 |
| `life` | 17,1 | 28,9 | 12,4 | 19,7 | 6,6 | 11,2 | 9,0 | 28,9 |
| `mandelbrot` | 13,9 | 15,5 | 10,7 | 12,6 | 6,4 | 6,5 | 3,2 | 10,0 |
| `maze` | 15,4 | 11,4 | 9,6 | 6,5 | 4,3 | 3,4 | 15,0 | 20,5 |
| `nmea` | 22,7 | 25,2 | 27,3 | 29,7 | 3,9 | 6,9 | 5,8 | 27,6 |
| `queens` | 9,0 | 8,1 | 6,6 | 6,7 | 3,8 | 3,7 | 3,9 | 10,8 |
| `sieve` | 4,7 | 5,0 | 3,9 | 4,3 | 2,1 | 2,1 | 19,2 | 25,3 |
| `words` | 11,8 | 12,8 | 11,2 | 10,4 | 3,6 | 3,6 | 8,2 | 19,0 |

По среднему геометрическому одиннадцати задач программа на Tcl занимает 92 %
времени программы на Lua на ESP32, 93 % на ESP32-S3 и 87 % на ESP32-P4. Больше
всего Tcl впереди в `levenshtein` и `life`. Lua впереди в `heapsort` и `maze`
на всех трёх платах, где Tcl работает в 1,3–1,5 раза дольше, и в `balls` на
ESP32.

Массивы чисел одного типа в Tcl — это векторы, и одна команда, `vector for`
или `vector reduce`, считает выражение по всем элементам. То же сравнение с
векторами в Tcl и таблицами в Lua: `fire` — пламя на поле 362x10 клеток, 20
кадров, `sound` — измерения по 1000 отсчётов, 5 раз:

| Задача | ESP32, векторы | ESP32, Lua | S3, векторы | S3, Lua | P4, векторы | P4, Lua | ОЗУ, векторы | ОЗУ, Lua |
| --- | ---: | ---: | ---: | ---: | ---: | ---: | ---: | ---: |
| `fire` | 49,2 | 227,2 | 32,8 | 185,2 | 15,1 | 109,0 | 16,0 | 65,8 |
| `heapsort` | 12,7 | 9,0 | 9,9 | 7,5 | 5,4 | 4,0 | 5,0 | 14,0 |
| `life` | 7,8 | 28,9 | 6,9 | 19,7 | 2,3 | 11,2 | 9,7 | 28,9 |
| `sieve` | 4,8 | 5,0 | 3,8 | 4,3 | 2,0 | 2,1 | 5,4 | 25,3 |
| `sound` | 7,5 | 22,1 | 6,0 | 17,7 | 1,7 | 10,5 | 9,3 | 18,0 |

Там, где одна команда считает много элементов, Tcl быстрее Lua в 3–7 раз,
больше всего на ESP32-P4: там, как и на ESP32-S3, работают векторные инструкции
чипа. Прочесть или записать один элемент не быстрее, чем в списке.

Flash Lua занимает меньше: 141 КБ на ESP32 с компилятором и четырьмя
библиотеками против примерно 240 КБ у Tcl с командами одиннадцати программ, оба
собраны с `-O2`; команды `vector` добавляют примерно 25 КБ. На чипе с 4 МБ flash и примерно 300 КБ свободного ОЗУ
десятки килобайт flash обычно не так важны, как килобайты ОЗУ.

Что делает каждая программа и как мерили:
[Tcl рядом с Lua](https://github.com/jef-sure/esp32-component-dgx/blob/main/docs/benchmarks-ru.md#tcl-рядом-с-lua).

### Tcl рядом с MicroPython

Те же программы на Python, на MicroPython 1.29.0, работают в 2,8 раза дольше,
чем на Tcl, на ESP32 и на ESP32-S3 и в 3,3 раза дольше на ESP32-P4, по среднему
геометрическому одиннадцати задач. Время в миллисекундах. ОЗУ — сколько самое
большее было занято на ESP32, в КБ, у MicroPython вместе с ещё не собранным
мусором:

| Задача | ESP32, Tcl | ESP32, MicroPython | S3, Tcl | S3, MicroPython | P4, Tcl | P4, MicroPython | ОЗУ, Tcl | ОЗУ, MicroPython |
| --- | ---: | ---: | ---: | ---: | ---: | ---: | ---: | ---: |
| `balls` | 9,5 | 17,8 | 5,9 | 13,4 | 2,7 | 7,4 | 5,1 | 26,2 |
| `circles` | 2,7 | 6,3 | 2,3 | 5,2 | 1,1 | 2,9 | 3,2 | 0,7 |
| `heapsort` | 13,0 | 35,1 | 10,2 | 28,7 | 5,4 | 15,3 | 10,6 | 2,8 |
| `levenshtein` | 15,8 | 46,4 | 10,3 | 34,1 | 5,4 | 19,6 | 5,5 | 42,8 |
| `life` | 17,1 | 42,8 | 12,4 | 34,9 | 6,6 | 19,7 | 9,0 | 13,3 |
| `mandelbrot` | 13,9 | 132,9 | 10,7 | 111,8 | 6,4 | 55,9 | 3,2 | 54,7 |
| `maze` | 15,4 | 42,1 | 9,6 | 34,7 | 4,3 | 21,6 | 15,0 | 10,3 |
| `nmea` | 22,7 | 22,4 | 27,3 | 21,1 | 3,9 | 6,2 | 5,8 | 19,2 |
| `queens` | 9,0 | 30,1 | 6,6 | 23,7 | 3,8 | 12,6 | 3,9 | 1,3 |
| `sieve` | 4,7 | 18,4 | 3,9 | 15,2 | 2,1 | 8,4 | 19,2 | 13,3 |
| `words` | 11,8 | 27,8 | 11,2 | 18,8 | 3,6 | 8,3 | 8,2 | 26,9 |

MicroPython впереди в `nmea` на ESP32-S3. Ядро его интерпретатора лежит в
IRAM, а весь код Tcl работал из flash.

При запуске MicroPython берёт кучу 64 КБ, сколько бы ни было нужно программе.
Прошивку можно собрать и с меньшей, тогда этим программам хватает меньшего ОЗУ,
чем занимает Tcl: элемент списка там 4 байта, а в Tcl — 8.

Как мерили и какая наименьшая куча нужна каждой программе:
[Tcl рядом с MicroPython](https://github.com/jef-sure/esp32-component-dgx/blob/main/docs/benchmarks-ru.md#tcl-рядом-с-micropython).

## Что входит в библиотеку

- Драйверы панелей ST7735, ST7789, ST7796S, ILI9341, NV3041A, NV3007, ST77916, GC9A01, GC9B72, SSD1351, SSD1306,
  SSD1309, SH1106, ST7565R, ST7920, SSD1322, JD9165, JD9365, ST7701S и AXS15231B,
  CO5300 для AMOLED и SSD1680 для электронной бумаги в чёрном, белом и
  красном; панели на параллельном RGB, описанные своими таймингами.
- Шины SPI, QSPI, I2C, 8-битная параллельная (I80), параллельная RGB и
  MIPI-DSI, каждая на тех чипах, где она есть: см. [Чипы](#чипы).
- Цветной виртуальный экран в ОЗУ и монохромный виртуальный экран в 1 бит.
  Они полезны и сами по себе, и как промежуточные буферы для анимации, и как
  теневые буферы за монохромными контроллерами. Виртуальный экран уходит на
  дисплей или на другой экран как есть или крупнее — квадратами или со
  сглаживанием (Scale2x, Scale3x и их варианты SFX), — повёрнутым или
  отражённым, с прозрачными пикселями; 8-битный — через таблицу цветов.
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
драйвера CO5300 (434 КБ при 466x466), туда не помещается.

## Документация

Кроме рецептов:

| Документ | Что в нём |
| --- | --- |
| [Первые шаги](https://github.com/jef-sure/esp32-component-dgx/blob/main/docs/first-steps-ru.md) ([en](https://github.com/jef-sure/esp32-component-dgx/blob/main/docs/first-steps-en.md)) | с нуля до своих программ: ESP-IDF, плата, пять небольших программ |
| [Справочник API](https://github.com/jef-sure/esp32-component-dgx/blob/main/docs/api-ru.md) ([en](https://github.com/jef-sure/esp32-component-dgx/blob/main/docs/api-en.md)) | все вызовы по заголовкам, флаги, цвета и таблицы, шины, пакеты, несколько задач, ориентация, опции Kconfig, известные ограничения |
| [Рецепты на каждый день](https://github.com/jef-sure/esp32-component-dgx/blob/main/docs/cookbook-ru.md) ([en](https://github.com/jef-sure/esp32-component-dgx/blob/main/docs/cookbook-en.md)) | мелкие задачи любой программы: текст по правому краю или по центру, значение, которое меняется на месте, перенос текста по ширине, знак градуса, кнопка, полоса прогресса, значок батареи, приглушённая подсветка, обрезка, два дисплея, картинка, которая выглядит неправильно |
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
