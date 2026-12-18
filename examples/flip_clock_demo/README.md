# DGX Flip Clock Demo

A flip clock on a CYD (ESP32, ILI9341 320x240 on SPI at 40 MHz). Hours and minutes sit on two cards that flip over
when they change, with the weekday and the date below. The time comes from the network.

## The time

[jef-sure/board-setup](https://components.espressif.com/components/jef-sure/board-setup) gives the clock its Wi-Fi and
its time:

1. On the first start the display shows a QR code. Espressif's ESP BLE Provisioning app (Google Play, App Store) scans
   it and sends the Wi-Fi credentials over Bluetooth; the clock then restarts.
2. From then on it connects by itself and sets the time by SNTP. Until then the cards show `--`. Once the time is
   known, the clock counts up from 00:00 in fast flaps, hours and minutes together, each flap starting when the
   previous one is halfway down; the last flip to the current time is a normal one. The hours usually stop first.
3. Holding BOOT for two seconds restarts the clock into its settings page, and the display shows the page's address
   as a QR code. The page sets the time zone.

The settings page is `main/settings.html`, a plain HTML form. `board_setup_form(settings.html)` in
`main/CMakeLists.txt` generates `settings_t` and `settings_get()` from it.

## The cards

`main/clock_face.c` draws the face and makes no ESP-IDF calls:

- A card is an 8-bit image where each value is a brightness: two halves with their own gradients, rounded corners,
  and digits in DejaVu Sans Condensed Bold. The font is 4 bits per pixel for smooth edges and is declared with
  `dgx_font_need()` in CMake.
- A 256-entry LUT turns the image into RGB565. A card in shadow is the same image through a darker LUT, computed in
  full colour and rounded once.
- A flip: the top half of the old card falls towards the slit as a flap, drawn with `dgx_draw_texture_quad_with()`
  with soft edges. Its free edge gets wider as it swings towards the viewer. Past halfway the flap shows the bottom
  half of the new card. It darkens as it turns away from the light, and the old bottom half gets its shadow. It falls
  with growing speed and bounces a little at the end.
- A card is composed in a frame buffer, card plus flap margins, and sent to the panel in one go, so nothing
  flickers. Only moving cards are redrawn.
- The layout is designed for 320x240 and scaled to the screen it runs on, as large as fits, centred. The fonts are
  given in points of the same design, and `dgx_fonts_scale(FIT 320 240 FRACTION)` in CMake scales them to the display
  the firmware is built for, so digits and cards keep their proportions.

Memory on the CYD: each card image takes 18 KB while it is in use. A flip needs two per card, the catch-up three per
card with two flaps in the air; the 164x124 frame buffer takes 40 KB. The serial log shows how long one frame of each
flip took to draw.

## Build and flash

From this directory:

```sh
idf.py set-target esp32
idf.py flash monitor
```

DGX comes from the ESP Component Registry here, because board-setup looks it up by its registry name.
