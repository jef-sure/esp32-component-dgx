# DGX в скетче Arduino

[English version](arduino-en.md)

Как рисовать на ESP32 с DGX из скетча: проект и сам скетч, библиотеки
Arduino, которые делят шину с дисплеем, и сборка того же проекта в
PlatformIO.

## Скетч Arduino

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
  `platformio.ini` — см. [PlatformIO](#platformio).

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

Всё остальное в DGX, включая шрифты, сделанные при сборке, работает в скетче
без изменений, как и [рецепты](cookbook-ru.md).

Пример: [examples/arduino_demo](../examples/arduino_demo).

## SPI и I2C вместе с библиотеками Arduino

С DGX на одном оборудовании встречаются две библиотеки Arduino:

- `SPI` и построенные на ней библиотеки, например `SD`, управляют своим
  хостом SPI напрямую, в обход драйвера ESP-IDF, которым пользуется DGX.
  Глобальный объект `SPI` занимает `SPI3_HOST` на ESP32 и `SPI2_HOST` на
  остальных чипах. Дисплею нужно дать отдельный хост или отдать библиотеке
  другой через `SPIClass(HSPI)`.
- `Wire` работает на драйвере I2C master из ESP-IDF, поэтому дисплей может
  делить шину с датчиками скетча (ESP-IDF 5.4 или новее):

  ```cpp
  Wire.begin(21, 22, 400000);
  auto i2c = (i2c_master_bus_handle_t)i2cBusHandle(0);
  dgx_screen_t *oled = dgx_ssd1306_init(dgx_i2c_init_on_bus(i2c, 0x3C, 400000), GPIO_NUM_NC, DGX_SSD1306_128X64, false);
  ```

## PlatformIO

Кто уже работает в PlatformIO, может собирать в нём тот же проект:
`framework = espidf, arduino` в `platformio.ini` запускает ту же сборку
CMake, `sdkconfig.defaults` продолжает работать, а `pio run -t menuconfig`
открывает ту же конфигурацию. Структуру проекта можно взять из примера
платформы `espidf-arduino-blink`, со скетчем в `src/`, и добавить:

```ini
[env:cyd]
platform = espressif32
framework = espidf, arduino
board = esp32dev
```

В PlatformIO Arduino приходит из пакета платформы, поэтому зависимостью там
не является; добавить нужно только `jef-sure/dgx` в `idf_component.yml`
рядом со скетчем.
