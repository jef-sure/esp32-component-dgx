# Рецепты DGX: картинки, спрайты и JPEG

[English version](cookbook-pictures-en.md)

Картинки из flash, из файлов PNG, SVG и JPEG и из отдельного раздела flash, на
дисплее в любом размере и под любым углом, с DGX на ESP32.

`scr` или `lcd` в коде — это дисплей, созданный как в
[минимальном примере](../README-ru.md#минимальный-пример).

Все рецепты по темам — в [общем списке](cookbook-ru.md).

## Содержание

- [Картинка любого размера под любым углом](#картинка-любого-размера-под-любым-углом)
- [Увеличенная пиксельная графика](#увеличенная-пиксельная-графика)
- [Спрайт или значок из flash](#спрайт-или-значок-из-flash)
- [Значок или логотип прямо на дисплее](#значок-или-логотип-прямо-на-дисплее)
- [Картинки из файлов PNG](#картинки-из-файлов-png)
- [Картинка JPEG](#картинка-jpeg)
- [Файлы в отдельном разделе flash (romfs)](#файлы-в-отдельном-разделе-flash-romfs)

## Картинка любого размера под любым углом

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
[Примитивы рисования](api-ru.md#примитивы-рисования).
Примеры: [examples/texture_demo](../examples/texture_demo) масштабирует, вращает и
раскачивает карточку (`card_corners()`),
[examples/flip_clock_demo](../examples/flip_clock_demo) переворачивает карточки
перекидных часов, тень на них даёт таблица цветов, а
[examples/soft_shapes_demo](../examples/soft_shapes_demo) поворачивает карточку
через `dgx_draw_texture_quad()` рядом с `dgx_draw_texture_quad_with()`,
растворяет карточку по карте прозрачности и двигает линзы из 8-битной
текстуры с прозрачными частями.

## Увеличенная пиксельная графика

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
Пример: [examples/pixel_scale_demo](../examples/pixel_scale_demo) показывает все
способы по очереди, со временем каждого.

## Спрайт или значок из flash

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
Пример: [examples/sprite_palette_demo](../examples/sprite_palette_demo).

## Значок или логотип прямо на дисплее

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
[Картинка из flash](api-ru.md#картинка-из-flash).

## Картинки из файлов PNG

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
[Картинки из PNG](pictures-ru.md).

## Картинка JPEG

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
[Картинки JPEG](api-ru.md#картинки-jpeg).
[examples/jpeg_demo](../examples/jpeg_demo)
рисует их на CYD.

## Файлы в отдельном разделе flash (romfs)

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
[Пакет файлов в отдельном разделе flash](romfs-ru.md).
Примеры, оба для CYD: [examples/romfs_demo](../examples/romfs_demo) —
скрипт на Tcl, его шрифт, значок и текст в пакете, и
[examples/tcl_panel](../examples/tcl_panel),
который берёт такие пакеты с карты SD. `idf.py res-kit` делает архив, с которым
пакеты для программы собирают без ESP-IDF:
[Набор для сборки пакетов](romfs-ru.md#набор-для-сборки-пакетов).
