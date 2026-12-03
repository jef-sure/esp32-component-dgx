# DGX в скетче Arduino

[English version](arduino-en.md)

Чего нет в рецепте [An Arduino sketch](../README.md#an-arduino-sketch) из
README: библиотеки Arduino, которые делят шину с дисплеем, и сборка того же
проекта в PlatformIO.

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
