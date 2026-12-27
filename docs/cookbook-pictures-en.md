# DGX cookbook: pictures, sprites and JPEG

[Русская версия](cookbook-pictures-ru.md)

Pictures from flash, from PNG, SVG and JPEG files and from a partition of their
own, put on the display at any size and angle, with DGX on an ESP32.

`scr` or `lcd` in the code is the display, made as in
[A minimal example](../README.md#a-minimal-example).

All recipes by topic: the [cookbook](cookbook-en.md).

## Contents

- [A picture at any size and angle](#a-picture-at-any-size-and-angle)
- [Pixel art made larger](#pixel-art-made-larger)
- [A sprite or an icon from flash](#a-sprite-or-an-icon-from-flash)
- [An icon or a logo straight on the display](#an-icon-or-a-logo-straight-on-the-display)
- [Pictures from PNG files](#pictures-from-png-files)
- [A JPEG picture](#a-jpeg-picture)
- [Files in a partition of their own (romfs)](#files-in-a-partition-of-their-own-romfs)

## A picture at any size and angle

Draw the picture once into a virtual screen, then put it on the display at
any size and onto any four corners.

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

To rotate or animate the picture, compute the four corners again for every
frame. The quad must be convex, or the call refuses it with
`ESP_ERR_INVALID_ARG`; the mapping is affine, without perspective.
For a whole number of times larger, a quarter turn or a mirror image, the
flags of a transfer do the same pixel for pixel, faster and with smoothing:
see [Pixel art made larger](#pixel-art-made-larger).

For motion slower than a pixel a frame, `dgx_draw_texture_quad_with()` takes
the corners in sixteenths of a pixel, mixes the four texels around each
point and makes the edges soft; a quad that is not a parallelogram it maps
in perspective:

```c
// x[], y[]: the corners as floats, top-left, top-right, bottom-right, bottom-left
dgx_texture_quad_t q = {.texture = tex, .tw = tex->width, .th = tex->height,
                        .flags = DGX_TEXTURE_BILINEAR | DGX_TEXTURE_SOFT};
for (int i = 0; i < 4; ++i) q.x[i] = lroundf(x[i] * DGX_SUBPIXEL), q.y[i] = lroundf(y[i] * DGX_SUBPIXEL);
dgx_draw_texture_quad_with(scr, &q);
```

Its texture may also be of 8 bits, indices into `lut` with an opacity for
each in `alpha`: a sprite with parts one sees through. `alpha_map`, an 8-bit
virtual screen as large as the texture, gives each texel an opacity of its
own, for a texture of either depth: a picture that fades out to its edges.
Soft edges and those
parts are mixed with what the screen has; on a display behind a bus, which
cannot be read, give `DGX_TEXTURE_PAPER` and the color under the picture in
`paper`. The rules and the speed:
[Drawing primitives](api-en.md#drawing-primitives).
Examples: [examples/texture_demo](../examples/texture_demo) scales, rotates and
wobbles a card (`card_corners()`),
[examples/flip_clock_demo](../examples/flip_clock_demo) flips the cards of a
clock, shading them through a LUT, and
[examples/soft_shapes_demo](../examples/soft_shapes_demo) turns a card by
`dgx_draw_texture_quad()` beside `dgx_draw_texture_quad_with()`, fades a card
by an alpha map and moves lenses of an 8-bit texture with translucent parts.

## Pixel art made larger

<picture>
  <source media="(prefers-color-scheme: dark)" srcset="https://raw.githubusercontent.com/jef-sure/esp32-component-dgx/main/docs/images/pixel-scale-dark.png">
  <img src="https://raw.githubusercontent.com/jef-sure/esp32-component-dgx/main/docs/images/pixel-scale-light.png" width="640" alt="A small picture three times as large: by squares, by Scale3x and by Scale3xSFX">
</picture>

A virtual screen can be put on a screen larger than it is: every pixel a
square of 2, 3 or more pixels, or smoothed at 2, 3 and 4, where the steps
of a slanted edge are filled in. The same flags turn the picture by a
quarter or mirror it and leave its pixels of value 0 out, on every
transfer:

```c
// a 160x120 frame of 8-bit indices on a 320x240 display, smoothed
dgx_vscreen8_to_screen16(lcd, 0, 0, frame, lut, DGX_VSCREEN_SCALE(2) | DGX_VSCREEN_SMOOTH);

// a 16-bit sprite into the 16-bit virtual screen of a scene:
// three times larger, mirrored, its pixels of value 0 left out
dgx_vscreen_to_screen(scene, x, y, sprite,
                      DGX_VSCREEN_SCALE(3) | DGX_VSCREEN_SMOOTH_SFX |
                      DGX_VSCREEN_ORIENTED(DgxOutputMirrorX) | DGX_VSCREEN_TRANSPARENT);
```

`DGX_VSCREEN_SMOOTH` is Scale2x at 2, Scale3x at 3 and Scale2x twice at 4:
a corner where two equal neighbours meet takes their pixel. Pixels are equal
when their values are, the indices and not their colors through a table.
`DGX_VSCREEN_SMOOTH_SFX` is Scale2xSFX and Scale3xSFX: a thin diagonal line
stays thin where Scale2x gives it lumps, and edges at 45 degrees come out
even at 3; it looks at more neighbours and does more work per pixel. A region
is smoothed as the whole picture is, so a frame may be sent by its changed
parts.

The scale may also be 1.5, the only fraction taken: 320x200 becomes 480x300
for a display of 480x320. The picture is made three times as large, then
every 2x2 pixels are mixed into one. Lines of one pixel stay equally thick,
and with `DGX_VSCREEN_SMOOTH` slanted edges come out even and soft:

```c
// BOARD_SCALE is given by the build, 1.5 for this board and 4 for one of 1280x800
dgx_vscreen8_to_screen16(lcd, 0, 0, frame, lut, DGX_VSCREEN_SCALE(BOARD_SCALE) | DGX_VSCREEN_SMOOTH);
```

Put a sprite with transparent pixels into the scene in RAM rather than
straight on a display behind a bus, which takes a transparent picture as runs
of pixels, a window each. Any other size or angle is a textured quad, see
[A picture at any size and angle](#a-picture-at-any-size-and-angle).
Example: [examples/pixel_scale_demo](../examples/pixel_scale_demo) shows every
way in turn, with the time each takes.

## A sprite or an icon from flash

Keep small pictures in flash as indexed pixels of 1, 4 or 8 bits and draw
them into an 8-bit virtual screen, then show it through a LUT. Pixel value 0
is transparent. A 4-bit picture gets its colors from a map of 15 indices, so
the same data in other colors only needs another map.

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

The picture is mirrored and rotated around its origin, so a sprite that
turns round stays where it stands. A 1-bit picture is drawn in `color`; an
8-bit one uses its values as indices, or a map of 255. A map is read whole,
however few colors the picture has, so its array must be 15 or 255 bytes
long. Unlike `dgx_vscreen_to_screen()`, the source is constant data rather
than a screen, it is clipped, and it can be recolored; mirrored or not, it
costs the same.
Example: [examples/sprite_palette_demo](../examples/sprite_palette_demo).

## An icon or a logo straight on the display

A picture in one color needs no virtual screen. `dgx_image_blit()` puts a
1-bit picture, or the silhouette of any other, on any screen in a color of
that screen; its zero bits leave the screen as it was, or take a color of
their own with `DGX_IMAGE_OPAQUE`, and the icon then goes whole, every pixel
once: an icon drawn again in its place does not blink.

```c
#include "dgx_image.h"

// 16 rows of 2 bytes, the left pixel in the high bit
static const uint8_t bell_bits[32] = { /* ... */ };
static const dgx_image_t bell = {.width = 16, .height = 16, .format = DGX_IMAGE_1BPP, .data = bell_bits};
dgx_image_blit(lcd, 100, 20, &bell, &(dgx_image_blit_t){.color = DGX_GOLD(dgx_rgb_to_16)});
// on a box of its own: the zero bits black
dgx_image_blit(lcd, 120, 20, &bell, &(dgx_image_blit_t){.flags = DGX_IMAGE_OPAQUE, .color = DGX_GOLD(dgx_rgb_to_16), .bg = 0});
```

A picture in the colors of the display stays in flash too: make a virtual
screen over its bytes and put it on the display as any other, with any flags
of the transfer.

```c
#include "dgx_vscreen.h"

// RGB565, two bytes a pixel, the high byte first
static const uint8_t logo[120 * 40 * 2] = { /* ... */ };
dgx_screen_t *picture = dgx_vscreen_from_array((void *)logo, 120, 40, 16, DgxScreenRGB);
dgx_vscreen_to_screen(lcd, 10, 10, picture, 0);
```

Such a screen is only read: never draw on it. Details:
[A picture from flash](api-en.md#a-picture-from-flash).

## Pictures from PNG files

The arrays of the two recipes above need not be written by hand. A need in
`CMakeLists.txt` makes a set of PNG files into one file of bytes, `.dgxi`,
when the program is built, at any depth of a virtual screen, and embeds it
at an address divisible by 4; the program reads its pictures in place.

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

A mask keeps how much of one color covers each pixel, for an icon with soft
edges in any color; an indexed picture of 1, 4 or 8 bits keeps the colors of
its PNG in a palette; a picture of pixels keeps the transparent places of its
PNG in a plane of opacity. Soft edges are mixed with what lies under them
where the screen can be read, and with a paper on a display behind a bus. An
SVG is drawn by resvg at the size the need asks, reckoned as the size of a
font: in points of the frame, millimetres or a share of the display. Colors,
needs kept in a file, fonts embedded the same way, a file from a file system:
[Pictures from PNG files](pictures-en.md).

## A JPEG picture

A JPEG is drawn as it is, from memory or read piece by piece, decoded by
blocks straight onto the screen: a photo larger than the memory of the chip
goes on the display, made smaller as it is decoded. Only the part of the
picture the screen shows is decoded. The calls need
`CONFIG_DGX_ENABLE_VSCREEN`.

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

An ESP32-P4 decodes a picture by its hardware, a chip of two processors on
both. The decoders, the memory they take, the times:
[JPEG pictures](api-en.md#jpeg-pictures).
[examples/jpeg_demo](../examples/jpeg_demo)
draws them on a CYD.

## Files in a partition of their own (romfs)

Pictures, fonts, texts and Tcl scripts can stay out of the firmware, in a
pack: one file, a romfs image, which the build makes of a directory and
writes into a partition of the flash. A new picture or a corrected text is
then flashed without the program, and the program still reads it in place,
with no copy in RAM.

```
# partitions.csv
res,      data, undefined, ,       1M
```

```cmake
dgx_image_need(wifi PNG art/wifi.png BITS 1 ROMFS res)          # into the pack, not into the firmware
dgx_romfs_create_partition_image(res ../res FLASH_IN_PROJECT)   # the files of res/ and that picture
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
    show_help(dgx_romfs_data(&res, &file), file.size);   /* a function of the program; no zero ends the text */
```

```sh
idf.py flash        # the program and the pack
idf.py res-flash    # the pack alone
```

The pack has a checksum and, if you give it one, a version.
The pack is whole only if `dgx_romfs_verify()` returns `ESP_OK`; the version,
`dgx_romfs_version()`, tells a pack made for another version of the program.
The same calls open a pack on an SD card and, in a program built for the
computer, from a file. `dgx_romfs_install()` writes a pack from a card into the
partition, so the program updates it by itself:
[A pack of files in a partition](romfs-en.md).
Examples, both for a CYD: [examples/romfs_demo](../examples/romfs_demo),
a Tcl script with its font, icon and text in a pack, and
[examples/tcl_panel](../examples/tcl_panel),
which takes such packs from an SD card. `idf.py res-kit` makes a zip with which
others make packs for the program and need no ESP-IDF:
[A kit for making packs](romfs-en.md#a-kit-for-making-packs).
