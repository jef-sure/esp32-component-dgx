# Скрипты Tcl на ESP32

[English version](tcl-en.md)

В DGX есть интерпретатор диалекта Tcl 8.6, его включает опция
`DGX_ENABLE_TCL`: процедуры, списки, словари, строки, байтовые строки,
классы и объекты. Скрипты компилируются в байт-код при сборке прошивки и
выполняются прямо из flash. Интерпретатор работает в задаче программы, и
скрипт, который встал на паузу, останавливает только себя. В диалекте
есть структуры, константы и перечисления. Всё, чего из Tcl 8.6 в нём нет,
перечислено с причинами в справочнике, в разделе
[Чего нет](tcl-reference-ru.md#чего-нет), а все прочие различия — в разделе
[Отличия от Tcl 8.6](tcl-reference-ru.md#отличия-от-tcl-86).

Готовый проект, в котором скрипт на Tcl мигает светодиодом CYD
(ESP32-2432S028R), создаётся и прошивается так, в оболочке с
активированным ESP-IDF:

```sh
idf.py create-project-from-example "jef-sure/dgx:tcl_hello"
cd tcl_hello
idf.py set-target esp32
idf.py flash monitor
```

Сам скрипт — `main/hello.tcl`. Для другой платы впишите в него её выводы, а
в `set-target` — её чип; что ещё понадобится, сказано в разделе
[Быстрый старт](tcl-start-ru.md#быстрый-старт).

- [Как начать](tcl-start-ru.md): Tcl на компьютере, консоль на плате,
  первая прошивка и что делает её часть на C, своя команда на C.
- [Основы Tcl](tcl-basics-ru.md): язык по урокам.
- [Векторы в Tcl](tcl-vectors-ru.md): для чего нужны массивы чисел и как
  пользоваться ими, чтобы они работали быстро.
- [Полное руководство](tcl-reference-ru.md): каждая команда и правило
  языка, отличия от Tcl 8.6, ошибки при сборке.
- [C API](tcl-c-api-ru.md): интерпретатор, модули, выполнение скриптов,
  лёгкие контексты, команды и классы на C, инструменты на компьютере.

Примеры: [tcl_host](../examples/tcl_host) — на компьютере;
[tcl_hello](../examples/tcl_hello), [tcl_draw](../examples/tcl_draw),
[tcl_chart](../examples/tcl_chart),
[tcl_flip_clock](../examples/tcl_flip_clock),
[tcl_console](../examples/tcl_console),
[romfs_demo](../examples/romfs_demo), скрипт которого лежит в отдельном
разделе flash, и [tcl_panel](../examples/tcl_panel), который берёт новые скрипты
с карты SD, а его сборка делает [набор](romfs-ru.md#набор-для-сборки-пакетов),
чтобы писать их без ESP-IDF, — на CYD.

DGX-UI пишет страницы виджетов на этом Tcl командами в стиле Tk, `column`, `row`,
`label`, `button`, `scale`, `checkbutton` и другими:
[Страницы на Tcl](https://github.com/jef-sure/esp32-component-dgx-ui/blob/main/docs/ru/tk.md).

Периферию и сеть скриптам даёт компонент [DGX Tcl Extra](https://components.espressif.com/components/jef-sure/dgx-tcl-extra),
командами и классами TclOO: АЦП, ШИМ, I²C, SPI, UART, Modbus, адресные
светодиоды, звук, Wi-Fi, HTTP, MQTT, сокеты, время по SNTP и BLE. Команда,
которая ждёт шину или сеть, ставит на паузу только свой скрипт. Что даёт
каждый набор, написано в его [README](https://github.com/jef-sure/esp32-component-dgx-tcl-extra/blob/main/README-ru.md).
