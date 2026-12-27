# DGX in an Arduino sketch

[Русская версия](arduino-ru.md)

How a sketch draws with DGX on an ESP32: the project and the sketch, the
Arduino libraries that share a bus with a display, and the same project built
by PlatformIO.

## An Arduino sketch

DGX is an ESP-IDF component, and the Arduino-ESP32 core is itself a layer
on top of ESP-IDF, so a sketch can call both APIs in one file. The sketch
stays an ordinary one — `setup()`, `loop()`, `millis()`, `delay()`,
`Serial` — while the project around it is an ESP-IDF project with Arduino
as a component, and DGX keeps its `menuconfig` configuration. What cannot
build it is the Arduino IDE, and PlatformIO with `framework = arduino`
alone: those use a precompiled ESP-IDF with a fixed configuration and never
run the CMake and Kconfig DGX brings. Two tools do:

- the **ESP-IDF tools**: `idf.py` on the command line, or the ESP-IDF
  extension of VS Code — the steps below;
- **PlatformIO** with `framework = espidf, arduino`: the same CMake build
  behind a `platformio.ini` — see [PlatformIO](#platformio).

With the ESP-IDF tools, add both libraries to `main/idf_component.yml`:

```yaml
dependencies:
  espressif/arduino-esp32: "^3.3.0"
  jef-sure/dgx: "*"
```

Arduino wants a 1 ms tick, and calls `setup()` and `loop()` from its own
`app_main()` when autostart is enabled. Put both into `sdkconfig.defaults`
with the DGX drivers you need:

```
CONFIG_FREERTOS_HZ=1000
CONFIG_AUTOSTART_ARDUINO=y
CONFIG_DGX_ENABLE_SPI=y
CONFIG_DGX_ENABLE_SPI_ILI_9341=y
```

The sketch is `main/main.cpp`, listed in `main/CMakeLists.txt` as
`idf_component_register(SRCS "main.cpp")`. The DGX headers are C++-ready
and are included as they are. C++ does not convert an `int` to an enum
implicitly, so pins are given as `GPIO_NUM_13`, not `13`. The display of a
CYD is on `SPI2_HOST`; Arduino's `SPI` keeps `SPI3_HOST`, where the CYD has
its SD card:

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

Everything else in DGX works in a sketch unchanged, fonts made at build time
included, and so do the recipes of the [cookbook](cookbook-en.md).

Example: [examples/arduino_demo](../examples/arduino_demo).

## SPI and I2C shared with Arduino libraries

Two Arduino libraries meet DGX on the hardware:

- `SPI`, and libraries built on it such as `SD`, drive their SPI host
  directly, past the ESP-IDF driver DGX uses. The global `SPI` object takes
  `SPI3_HOST` on an ESP32 and `SPI2_HOST` on the other chips. Give the
  display a host of its own, or give the library the other one with
  `SPIClass(HSPI)`.
- `Wire` runs on the ESP-IDF I2C master driver, so a display can share its
  bus with the sensors of the sketch (ESP-IDF 5.4 or newer):

  ```cpp
  Wire.begin(21, 22, 400000);
  auto i2c = (i2c_master_bus_handle_t)i2cBusHandle(0);
  dgx_screen_t *oled = dgx_ssd1306_init(dgx_i2c_init_on_bus(i2c, 0x3C, 400000), GPIO_NUM_NC, DGX_SSD1306_128X64, false);
  ```

## PlatformIO

PlatformIO builds the same project for those who already use it:
`framework = espidf, arduino` in `platformio.ini` runs the same CMake
build, `sdkconfig.defaults` keeps working, and `pio run -t menuconfig`
opens the same configuration. Take the layout of the platform's
`espidf-arduino-blink` example, with the sketch under `src/`, and:

```ini
[env:cyd]
platform = espressif32
framework = espidf, arduino
board = esp32dev
```

Arduino comes from the platform package in PlatformIO, so it is not a
dependency there; `jef-sure/dgx`, named in an `idf_component.yml` next to
the sketch, is the only one to add.
