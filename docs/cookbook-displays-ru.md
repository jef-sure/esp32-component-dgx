# Рецепты DGX: OLED, электронная бумага и MIPI-DSI

[English version](cookbook-displays-en.md)

Чем особенны разные виды дисплеев и что есть у каждого, с DGX на ESP32.
Подсветка, обрезка, два дисплея сразу и картинка, которая выглядит
неправильно, — в [рецептах на каждый день](cookbook-ru.md#дисплей); все
контроллеры и их конструкторы — в [Поддерживаемых панелях](panels-ru.md).

Все рецепты по темам — в [общем списке](cookbook-ru.md).

## Содержание

- [Монохромный OLED](#монохромный-oled)
- [Электронная бумага: чёрный, белый и красный](#электронная-бумага-чёрный-белый-и-красный)
- [Электронная бумага: 16 оттенков серого](#электронная-бумага-16-оттенков-серого)
- [Дисплей MIPI-DSI без разрывов](#дисплей-mipi-dsi-без-разрывов)
- [Поворот экрана](#поворот-экрана)
- [Рисование из нескольких задач](#рисование-из-нескольких-задач)
- [LVGL поверх DGX](#lvgl-поверх-dgx)

## Монохромный OLED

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

## Электронная бумага: чёрный, белый и красный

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

## Электронная бумага: 16 оттенков серого

Панель M5Paper с контроллером IT8951. Рисование меняет картинку в ОЗУ, 260
КБ в PSRAM; панель показывает её по вызову `dgx_it8951_refresh()` за
0,15-0,47 с, смотря по режиму, и держит без питания. Цвет — оттенок серого в
старшей тетраде, от `0 << 4`, чёрного, до `15 << 4`, белого.

```c
#include "bus/dgx_spi_esp32.h"
#include "drivers/it8951.h"
#include "fonts/DejaVuSansBook32.h"

// the M5Paper; GPIO 2 and 23, the power of the board and of the panel, are high already
dgx_bus_protocols_t *bus = dgx_spi_init(SPI2_HOST, SPI_DMA_CH_AUTO, GPIO_NUM_12, GPIO_NUM_13, GPIO_NUM_14,
                                        GPIO_NUM_15, GPIO_NUM_NC, 20 * 1000 * 1000); // MOSI, MISO, SCK, CS, no D/C
dgx_screen_t *paper = dgx_it8951_init(bus, GPIO_NUM_NC, GPIO_NUM_27); // no reset line, HRDY
dgx_it8951_clear(paper); // once after the power comes on

dgx_font_context_t text = {.scr = paper, .font = &DejaVuSansBook32, .color = 0 << 4};
dgx_font_draw(&text, 40, 80, "Hello");
dgx_fill_circle(paper, 480, 270, 100 | DGX_PEN_SOFT, 9 << 4);
dgx_it8951_refresh(paper, DGX_IT8951_GC16);

dgx_fill_rectangle(paper, 64, 400, 128, 64, 0 << 4); // a button pressed
dgx_it8951_refresh(paper, DGX_IT8951_DU);            // sends this rectangle only
```

`DGX_IT8951_GC16` нужен для картинок, `DGX_IT8951_DU` и ещё более быстрый
`DGX_IT8951_A2` показывают только чёрный и белый. На панели остаются следы
прошлой картинки; чтобы их убрать, время от времени весь экран показывают в
GC16 два раза подряд. Вызов возвращается, когда картинка отправлена, а
`dgx_it8951_busy()` говорит, меняется ли ещё панель. Все режимы и их время —
в [списке панелей](panels-ru.md).

## Дисплей MIPI-DSI без разрывов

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

Пример: [examples/dsi_demo](../examples/dsi_demo). Другие режимы обновления,
ровная частота кадров и настройки платы:
[docs/dsi-usage-ru.md](dsi-usage-ru.md)
([English](dsi-usage-en.md)).

## Поворот экрана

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
[Управление дисплеем](api-ru.md#управление-дисплеем).

Виртуальный экран не поворачивают; его ставят на дисплей повёрнутым, с
`DGX_VSCREEN_ORIENTED(o)` среди флагов передачи, см.
[Прокрутка текста](cookbook-text-ru.md#прокрутка-текста).

См. [Координаты и ориентация](api-ru.md#координаты-и-ориентация).

## Рисование из нескольких задач

Экран работает с одной задачей за раз. Пусть одна задача владеет дисплеем и
рисует, а остальные шлют ей сообщения или готовые виртуальные экраны; или
защищайте каждый пакет своим мьютексом. Оба способа описаны в разделе
[Рисование из нескольких задач](api-ru.md#рисование-из-нескольких-задач).

## LVGL поверх DGX

[jef-sure/dgx-lvgl](https://components.espressif.com/components/jef-sure/dgx-lvgl)
([исходники](https://github.com/jef-sure/esp32-component-dgx-lvgl)) делает
любой 16-битный экран DGX дисплеем LVGL — на SPI, QSPI, 8-битной
параллельной шине или MIPI-DSI.
