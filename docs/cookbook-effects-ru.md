# Рецепты DGX: палитры, переходы и прозрачность

[English version](cookbook-effects-en.md)

Затухание, плавные переходы, мягкие фигуры и полупрозрачные кнопки с DGX на
ESP32, в том числе на дисплеях, которые нельзя прочитать обратно.

`scr` или `lcd` в коде — это дисплей, созданный как в
[минимальном примере](../README-ru.md#минимальный-пример).

Все рецепты по темам — в [общем списке](cookbook-ru.md).

## Содержание

- [Палитра, затухание и вспышка](#палитра-затухание-и-вспышка)
- [Плавный переход между двумя картинками](#плавный-переход-между-двумя-картинками)
- [Мягкая фигура как штамп](#мягкая-фигура-как-штамп)
- [Полупрозрачные кнопки поверх картинки](#полупрозрачные-кнопки-поверх-картинки)

## Палитра, затухание и вспышка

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
Пример: [examples/sprite_palette_demo](../examples/sprite_palette_demo).

## Плавный переход между двумя картинками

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
Пример: [examples/alpha_demo](../examples/alpha_demo).

## Мягкая фигура как штамп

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
Пример: [examples/alpha_demo](../examples/alpha_demo).

## Полупрозрачные кнопки поверх картинки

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

Пример: [examples/alpha_demo](../examples/alpha_demo) то проявляет, то
растворяет слой кнопок поверх прокручивающейся картинки.
