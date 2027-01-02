# DGX Tcl Flip Clock

A flip clock on a CYD (ESP32-2432S028R: an ESP32 with a 320x240 ILI9341 on SPI), written in Tcl. Hours and minutes sit on two cards whose halves flip over when they change, with the weekday and the date below. The time comes from the network. [flip_clock_demo](../flip_clock_demo) is the same clock in C.

The program in C, `main/main.c`, sets up the display, the network and the [Tcl interpreter of DGX](../../docs/tcl-en.md). The clock itself is the script, `main/flip_clock.tcl`: the cards, the falling flaps, the date and the button.

## The time

[jef-sure/board-setup](https://components.espressif.com/components/jef-sure/board-setup) gives the clock its Wi-Fi and its time:

1. On the first start the clock opens a Wi-Fi access point, `CLOCK-` and six characters, and the display shows its QR code. The phone's camera scans it and joins, and the page to choose the network opens by itself; no application is needed. Once it has the network, the clock restarts.
2. From then on it connects by itself and sets the time by SNTP. Until then the cards show `00` and the line below says "Waiting for the time". Once the time is known, the cards count up to it in fast flaps, each starting when the previous one is halfway down; the last flap of each card falls at the normal speed.
3. Holding BOOT for two seconds restarts the clock into its settings page, and the display shows the page's address as a QR code. The page sets the time zone.

The settings page is `main/settings.html`, a plain HTML form. `board_setup_form(settings.html)` in `main/CMakeLists.txt` makes code from it, and the script reads the settings with `board_setup get`.

## The script

What the program gives the script:

- the display, as the reference `&screen`, and two fonts made at build time by `dgx_font_need()`, `&font_digits` and `&font_small`;
- memory for the screens the script makes, by `dgx_tcl_draw_memory()`.

The commands `dgx`, `gpio` and `uptime` are those of DGX, `board_setup` comes with board-setup, and `clock` with [jef-sure/dgx-tcl-extra](https://components.espressif.com/components/jef-sure/dgx-tcl-extra), where `CONFIG_DGX_TCL_EXTRA_CLOCK` turns it on. `dgx_tcl_init()` adds those the script calls.

How the clock works:

- `cards` is a list of two structures `card_t`, and each has a list of its flaps, structures `flap_t`. The script changes them in place by [paths](../../docs/tcl-reference-en.md#paths): `set cards($card_index.flaps.$t.start_time) $next`.
- `catch_up` compares the cards with the time and puts the flaps they need into the list, each with the time it starts at. The angle of a flap depends only on the time since its start, so a slow frame does not slow the flap down.
- A flap is an 8-bit image of half a card, where each value is a brightness. `dgx quad` draws it as a quadrilateral with soft edges, through a table of colors that darkens it as it turns away from the light. An image takes 9 KB and lives as long as its flap.
- A card is drawn in a screen in memory, with its flaps and the shadow they cast, and `dgx vscreen copy` sends it to the display whole, so nothing flickers. A card that stands still is not drawn again.
- The layout is designed for 320x240 and scaled to the screen it runs on, as are the fonts, by `dgx_fonts_scale()` in `main/CMakeLists.txt`.

On the CYD a frame with one falling flap takes 25 ms, which gives 37 frames a second.

## Build and flash

From this directory:

```sh
idf.py set-target esp32
idf.py flash monitor
```

The script is compiled with the firmware: a misspelt command or a wrong number of words stops the build with its file and line. The build makes the two fonts, and needs a C compiler with FreeType and fontconfig, and the DejaVu fonts installed; see [docs/fonts-en.md](../../docs/fonts-en.md).

`sdkconfig.defaults` runs the flash at 80 MHz in QIO mode, with which a frame takes a quarter less time. If a board does not start with it, remove the two lines `CONFIG_ESPTOOLPY_FLASHMODE_QIO` and `CONFIG_ESPTOOLPY_FLASHFREQ_80M`.

DGX comes from the ESP Component Registry here, because board-setup and dgx-tcl-extra look it up by its registry name.
