# First steps

[Русская версия](first-steps-ru.md)

*For: a first program with DGX, from nothing. Five small programs, each a
step further than the one before, each one first in a window on the
computer, then on a board.*

- [Step 0: ESP-IDF and the first build](#step-0-esp-idf-and-the-first-build)
- [Step 1: a screen and a greeting](#step-1-a-screen-and-a-greeting)
- [Step 2: text that changes](#step-2-text-that-changes)
- [Step 3: shapes and colors](#step-3-shapes-and-colors)
- [Step 4: motion without flicker](#step-4-motion-without-flicker)
- [Step 5: a photo and an icon](#step-5-a-photo-and-an-icon)
- [Where next](#where-next)

## Step 0: ESP-IDF and the first build

DGX is a component of ESP-IDF, the framework of Espressif for its chips.
What you need:

- **ESP-IDF 6.** The installer of Espressif, EIM, puts it in on Windows,
  Linux and macOS, or the ESP-IDF extension of VS Code, which runs the same
  installer.
- **A board.** The steps show the CYD, the ESP32-2432S028R; every other
  board of [jef-sure/boards](https://github.com/jef-sure/esp32-component-boards#the-boards)
  runs the same programs.
- **For the window on the computer,** which shows the display of the board
  before there is a board: Linux, or macOS, with SDL2. On Debian and Ubuntu
  `sudo apt install build-essential libsdl2-dev libbsd-dev`. ESP-IDF builds
  a program for the computer on Linux and macOS only: on Windows the steps
  go straight to the board, or everything goes in Linux under WSL2, see
  below.

Every command runs in a terminal of ESP-IDF, where `idf.py --version`
answers. How to open one, in VS Code or not, and what to do when VS Code
asks for a configuration: [Getting started of
boards](https://github.com/jef-sure/esp32-component-boards/blob/main/docs/en/getting-started.md).

The first program, in a folder of its own:

```sh
compote project create-from-example -p hello jef-sure/dgx:first_steps_1_hello
cd hello
```

On the computer, Linux or macOS: the first build takes a few minutes, as
ESP-IDF builds itself too, then a window opens with the display of the CYD
in it.

```sh
idf.py build && build/host_cyd_s028r/first_steps_1_hello.elf
```

On the board, on USB, from any system:

```sh
idf.py --preset cyd_s028r build flash monitor
```

On Windows this is the only one: a plain `idf.py build` builds the program
for the computer, which ESP-IDF does not build there. `monitor` shows what
the program prints; Ctrl+] leaves it.

**Windows with the window.** Linux under WSL2 runs everything of these
steps as Linux does: the window shows on the desktop of Windows, by WSLg of
Windows 11 and of a recent Windows 10. Keep the projects in the home folder
of Ubuntu, not on a disk of Windows under `/mnt/c`: a build there is much
slower.

- In PowerShell: `wsl --install -d Ubuntu`, then the terminal of Ubuntu.
- In Ubuntu: ESP-IDF 6 by EIM for Linux, and the `apt` line above.
- VS Code of Windows opens a folder of Ubuntu by its WSL extension: `code .`
  in the terminal of Ubuntu; the ESP-IDF extension goes in on the side of
  WSL too.
- The board on USB belongs to Windows; [usbipd-win](https://github.com/dorssel/usbipd-win)
  hands it to Linux. In PowerShell as administrator, once:
  `usbipd bind --busid <busid>`, the bus id from `usbipd list`; then after
  every plugging in, `usbipd attach --wsl --busid <busid>`. In Ubuntu the
  board is `/dev/ttyUSB0` or `/dev/ttyACM0`.

## Step 1: a screen and a greeting

![The greeting in the window on the computer](https://raw.githubusercontent.com/jef-sure/esp32-component-dgx/main/docs/images/first-steps-1.png)

The program of step 0,
[first_steps_1_hello](https://github.com/jef-sure/esp32-component-dgx/tree/main/examples/first_steps_1_hello).
It takes the display of the board, paints it in one color and writes a
greeting in the middle.

```c
board_display_t display = {0};
board_display_init(&display);                      /* the board sets its display up */
dgx_screen_t *screen = board_dgx_screen(&display); /* and DGX draws on it */
```

The program never names a pin or a driver: `jef-sure/boards` knows them for
the board chosen. On another board the same code draws the same, at the
size of that display.

```c
const uint32_t paper = dgx_screen_rgb(screen, 25, 25, 112);
dgx_fill_rectangle(screen, 0, 0, screen->width, screen->height, paper);
```

A color is made for the screen it goes on, from red, green and blue of 0
to 255: one display takes 16 bits a pixel, another 18 or 24.
`dgx_fill_rectangle()` paints the whole screen: from the top left corner,
`0, 0`, as wide and as high as the screen.

```c
const dgx_font_context_t big = {.scr = screen, .font = &DejaVuSansBook32, .color = letters, .bg = paper, .flags = DGX_FONT_BG};
dgx_font_draw(&big, x, y, "Hello,");
```

A text is drawn by a font context: the screen, the font, the color and the
paper. `y` is the base line, the line the letters stand on, not their top.
`dgx_font_bounds()` measures a text first, so the program puts its middle
in the middle of the screen.

**Make it yours.** Put your name into `NAME` and your colors into `PAPER`
and `INK`, then `idf.py build` again.

**Softer letters and your language,** when you want them. The font that
comes with DGX has the letters of English and hard edges, each pixel ink or
paper. A font the build makes from the faces on the computer can have soft
edges, which on a small display read as a finer screen, and the letters of
any language. The build needs a C compiler of the computer, FreeType,
fontconfig and the DejaVu fonts for it; on Debian and Ubuntu:

```sh
sudo apt install libfreetype-dev pkg-config fontconfig fonts-dejavu-core
```

On Windows such a build goes in Linux under WSL2, as above.

Then take the `#` off the line in `main/CMakeLists.txt`:

```cmake
dgx_font_need(greeting SIZE 32px POSTSCRIPT DejaVuSans BITS 4 LETTERS " !,.-'ABC...xyzАБВ...эюя")
```

It asks for DejaVu Sans of 32 pixels with the letters listed and no
others; `BITS 4` keeps how much of each pixel a letter covers. After
`idf.py build` the program finds the font, `dgx_font_greeting`, and writes
the greeting with it; the paper it names is what the soft edges are mixed
with, as a display cannot tell what lies under a letter. A name in another
language: add its letters to `LETTERS`. More on such fonts:
[Fonts made at build time](fonts-en.md).

**Another board.** Its name from [the
boards](https://github.com/jef-sure/esp32-component-boards#the-boards):

```sh
python3 managed_components/jef-sure__boards/tools/board_select.py <board> .
idf.py --preset <board> build flash monitor
```

If the picture comes out mirrored, upside down or in wrong colors, the
board's data in boards is wrong, not the program: [When the picture looks
wrong](cookbook-en.md#when-the-picture-looks-wrong) tells what each sign
means.

Each next step is a program of its own, made the same way as the first:

```sh
compote project create-from-example -p text jef-sure/dgx:first_steps_2_text
```

## Step 2: text that changes

![The time and the taps in the window on the computer](https://raw.githubusercontent.com/jef-sure/esp32-component-dgx/main/docs/images/first-steps-2.png)

[first_steps_2_text](https://github.com/jef-sure/esp32-component-dgx/tree/main/examples/first_steps_2_text): the time since the start,
every second, and the number of taps on the display. On the computer the
mouse is the finger.

```c
const dgx_font_context_t value = {.scr = screen, .font = &IBMPlexMonoMedium28, .color = ink, .bg = paper, .flags = DGX_FONT_FILL};
```

A value that changes is written over the one before it in the same place.
Two things keep it clean. The font has all its digits as wide, so `10:59`
and `11:00` take the same room. `DGX_FONT_FILL` fills the cell of the text
with `bg` before the letters go on it, so the old value goes with that
cell, not in a separate wipe the display would show for a moment.

```c
dgx_di_pointer_read(fingers, now_ms);
const bool down = dgx_di_pointer_first(fingers, &x, &y);
if (down && !was_down) ++taps;
```

The fingers come from the touch panel of the board, in pixels of the
display: `board_touch_start()` sets the panel up, `board_dgx_di_pointer()`
gives them, read every 20 ms. A tap is a finger down now that was not down
at the read before. A board without a touch panel builds the same program,
without that part.

**Make it yours.** Change the words over the values, show hours and minutes
only, count something else.

## Step 3: shapes and colors

![A house, a tree, the sun and a flag in the window on the computer](https://raw.githubusercontent.com/jef-sure/esp32-component-dgx/main/docs/images/first-steps-3.png)

[first_steps_3_shapes](https://github.com/jef-sure/esp32-component-dgx/tree/main/examples/first_steps_3_shapes): a picture made of the
shapes of DGX.

```c
dgx_fill_rectangle(screen, x, y, width, height, color); /* from the top left corner */
dgx_fill_circle(screen, x, y, radius, color);           /* by its middle */
dgx_fill_triangle(screen, x1, y1, x2, y2, x3, y3, color);
dgx_draw_line(screen, x1, y1, x2, y2, color);
```

`fill` paints a shape whole, `draw` its outline. Every size and place is
counted from the size of the screen, `screen->width` and `screen->height`,
so the picture fills a display of any size.

```c
#define RGB(r, g, b) dgx_screen_rgb(screen, r, g, b)
dgx_fill_circle(screen, x, y, r, DGX_GOLD(RGB));
```

The colors have the names of CSS, `DGX_GOLD`, `DGX_SKYBLUE`,
`DGX_FORESTGREEN`. Such a name takes the way to make a color: here `RGB`,
which makes it for this screen, so the same name is right on a display of
16, 18 or 24 bits a pixel.

**Make it yours.** The flag in `flag()` is that of the Soviet Union: a red
cloth, and a sickle, a hammer and a star made of an arc, thick lines and
lines, placed by its statute and drawn larger than it says, as a small
picture needs. Draw the flag of your country there, or add a fence, a cloud, a
second house.

## Step 4: motion without flicker

![The ball in the window on the computer](https://raw.githubusercontent.com/jef-sure/esp32-component-dgx/main/docs/images/first-steps-4.png)

[first_steps_4_motion](https://github.com/jef-sure/esp32-component-dgx/tree/main/examples/first_steps_4_motion): a ball that flies over the
screen and bounces off its edges; a tap throws it toward the finger.

A ball moved straight on a display blinks: it is wiped in the old place and
drawn in the new one, and for a moment the display shows the place without
it. So each frame is drawn in memory first and goes to the display in one
piece.

```c
dgx_screen_t *piece = dgx_vscreen_init(side, side, screen->color_bits, screen->rgb_order);
...
dgx_fill_rectangle(piece, 0, 0, side, side, paper);        /* the paper */
dgx_fill_circle(piece, nx - left, ny - top, RADIUS, ball); /* the ball where it is now */
dgx_vscreen_to_screen(screen, left, top, piece, 0);        /* to the display, at once */
```

A virtual screen is a screen in memory: DGX draws on it as on a display.
This one is small, the ball with the way it goes in a frame around it, so
it covers the old place of the ball and the new one. Painted with the paper,
the ball drawn in it, it goes to the display at `left`, `top`: the old ball
is gone and the new one there at once. A whole frame of 320x240 would take
150 KB of memory; this piece takes a few. Virtual screens are turned on by
`CONFIG_DGX_ENABLE_VSCREEN` in the `sdkconfig.defaults` of the program.

**Make it yours.** A larger or faster ball, a bounce that keeps less of the
speed each time, two balls.

## Step 5: a photo and an icon

![The photo, the icon and the words in the window on the computer](https://raw.githubusercontent.com/jef-sure/esp32-component-dgx/main/docs/images/first-steps-5.png)

[first_steps_5_pictures](https://github.com/jef-sure/esp32-component-dgx/tree/main/examples/first_steps_5_pictures): a JPEG photo as large
as the screen takes it, and over its bottom a band with an icon and words.

```c
dgx_jpeg_t jpeg = {.data = photo, .size = photo_size, .reduce = 1};
dgx_jpeg_size(&jpeg, &w, &h);
while (jpeg.reduce < 8 && (w / jpeg.reduce > screen->width || h / jpeg.reduce > screen->height)) jpeg.reduce *= 2;
dgx_jpeg_draw(screen, (screen->width - w / jpeg.reduce) / 2, (screen->height - h / jpeg.reduce) / 2, &jpeg, 0);
```

The photo is embedded as it is, `EMBED_FILES photo.jpg` in
`main/CMakeLists.txt`, and decoded on the board. Its size comes from its
header; it is made 1, 2, 4 or 8 times smaller as it is decoded, the least
that fits, and goes to the display piece by piece, never whole in memory: a
photo of 1280x960 on a board with no PSRAM.

```cmake
dgx_image_need(icon PNG icon.png BITS 4 MASK)
```

The icon is made while the program is built from its PNG: a mask of 4 bits,
how much of each pixel it covers. Drawn with `DGX_IMAGE_SILHOUETTE` in one
color, its soft edges mixed with the paper, as the words of step 1 are.

**Make it yours.** Your photo into `main/photo.jpg`, your icon, a PNG with
transparency, into `main/icon.png`, your words into `WORDS`.

## Where next

- **Recipes** of the [README](../README.md#recipes): short answers by what
  you want done, each with an example to run.
- **The [cookbook](cookbook-en.md):** the small tasks of every program, a
  button, a progress bar, text wrapped to a width, the backlight dimmed.
- **The [examples](../examples)** by topic, and every call in [the API
  reference](api-en.md).
- **A device with screens and settings,** values from other tasks, buttons
  and sliders: [jef-sure/dgx-ui](https://github.com/jef-sure/esp32-component-dgx-ui).
- **A game:** [jef-sure/dgx-ge](https://github.com/jef-sure/esp32-component-dgx-ge).
- **Already at home in LVGL:** [jef-sure/dgx-lvgl](https://github.com/jef-sure/esp32-component-dgx-lvgl).
- **A board that is not in the catalog:** [adding a
  board](https://github.com/jef-sure/esp32-component-boards/blob/main/docs/en/adding-a-board.md)
  of boards.
