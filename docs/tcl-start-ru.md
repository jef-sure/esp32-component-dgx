# Tcl на ESP32: как начать

[English version](tcl-start-en.md)

*Для кого: для программиста ESP32, который не писал на Tcl или знает его по
`tclsh`. Сначала готовый проект, потом Tcl на компьютере, консоль на CYD,
своя прошивка, разбор её части на C и своя команда на C.*

В DGX есть интерпретатор диалекта Tcl 8.6. Это не `tclsh`,
перенесённый на микроконтроллер, и четыре вещи в нём устроены иначе:

- Скрипты компилируются в байт-код при сборке прошивки. Готовый модуль
  вкладывается в прошивку и выполняется прямо из flash, а в ОЗУ лежат
  только значения, которые скрипты заводят по ходу работы. Опечатка в
  имени команды или неверное число аргументов останавливает сборку с
  указанием файла и строки.
- Своей задачи у интерпретатора нет. Он работает в задаче программы,
  которая вызывает его в своём цикле. `after 500` ставит на паузу только
  тот скрипт, который его вызвал, а задача тем временем рисует, разбирает
  свои очереди и выполняет другие скрипты.
- Что доступно скриптам, решает программа: встроенные команды, наборы
  команд DGX (`gpio` для выводов, `dgx` для рисования, `romfs` для файлов
  пакета) и команды на C, которые добавляет сама программа.
- Числа 32-битные, как их считает чип. Целое число лежит в пределах от
  -2147483648 до 2147483647, а результат, который не помещается, — это
  ошибка `integer overflow`. Число с плавающей точкой — это `float` из C,
  около 7 значащих цифр: `expr {100.0 / 3}` даёт 33.333332, а `tclsh` —
  33.333333333333336.

В остальном скрипт, который в DGX выполняется без ошибки, даёт в `tclsh`
8.6 тот же результат. Остальные отличия перечислены в
[полном руководстве](tcl-reference-ru.md); например, ноль в начале не
делает число восьмеричным.

- [Быстрый старт](#быстрый-старт)
- [Tcl на компьютере](#tcl-на-компьютере)
- [Консоль на плате](#консоль-на-плате)
- [Своя первая прошивка](#своя-первая-прошивка)
- [Что делает main.c](#что-делает-mainc)
- [Своя команда на C](#своя-команда-на-c)
- [Что дальше](#что-дальше)

## Быстрый старт

Эти команды создают проект из примера
[tcl_hello](../examples/tcl_hello), собирают его и прошивают в CYD
(ESP32-2432S028R). ESP-IDF должен быть активирован:

```sh
idf.py create-project-from-example "jef-sure/dgx:tcl_hello"
cd tcl_hello
idf.py set-target esp32
idf.py flash monitor
```

Первая команда берёт пример из ESP Component Registry, оттуда же сборка
возьмёт и саму DGX. Светодиод платы мигает, а каждое нажатие кнопки BOOT
переключает цвет.

Скрипт лежит в `main/hello.tcl`: поменяйте его и снова запустите
`idf.py flash monitor`. Для другой платы впишите в скрипт выводы её
светодиода и кнопки, а в `set-target` — её чип, например `esp32s3`.

Сборке нужен компилятор C на компьютере: им собирается компилятор
скриптов. В Linux и macOS он обычно есть, а в Windows поставьте MinGW-w64,
например из MSYS2, и добавьте его `gcc` в PATH.

Чтобы набирать команды Tcl прямо на плате, создайте проект из
`jef-sure/dgx:tcl_console`, см. [Консоль на плате](#консоль-на-плате).

## Tcl на компьютере

Язык можно попробовать ещё без платы. Нужна копия репозитория DGX,
`git clone https://github.com/jef-sure/esp32-component-dgx`, и оболочка,
в которой ESP-IDF не активирован (его компоновщик не собирает программы
для компьютера):

```sh
make -C examples/tcl_host
```

Для этого нужны компилятор C и `make`. В `examples/tcl_host/build-host/`
появятся три программы: компилятор `dgx_tclc`, оболочка `dgx_tclsh` и
пример `thermostat`.

`dgx_tclsh` — это Tcl из DGX с приглашением. Как и `tclsh`, он выполняет
каждую набранную строку и печатает результат:

```
$ examples/tcl_host/build-host/dgx_tclsh
% set l [lsort -integer {5 3 8 1}]
1 3 5 8
% proc sq {x} {
>     expr {$x * $x}
> }
% lmap v $l {sq $v}
1 9 25 64
% expr {1 / 0}
divide by zero
% after 300 {puts later}
after#0
%
later
% puts now
now
```

`after 300 {puts later}` откладывает скрипт и сразу возвращает управление.
Скрипт выполняется, пока приглашение ждёт следующую строку: через 300 мс
`later` печатается с новой строки, и под ним снова появляется приглашение.
Набранное до этого не теряется и войдёт в строку, хотя на экране его уже
не видно; Ctrl-R покажет его снова. Когда ввод кончается (Ctrl-D),
`dgx_tclsh` сначала выполняет скрипты, которые ещё ждут своего срока, как
в конце файла, и только потом завершается. В сборке MinGW под Windows
`poll()` для стандартного ввода нет, и там такой скрипт выполнится только
тогда, когда придёт следующая строка.

Файл `dgx_tclsh` сначала компилирует целиком, как это делает сборка
прошивки, и выполняет, только если компиляция прошла. В последней строке
`area.tcl` опечатка:

```tcl
puts "start"
proc area {w h} {
    expr {$w * $h}
}
puts [area 3 4]
puts [aera 3 4]
```

```
$ examples/tcl_host/build-host/dgx_tclsh area.tcl
area.tcl:6: invalid command name "aera"
```

Ничего не напечатано, даже `start`: ошибка останавливает файл до того, как
выполнится его первая строка. `tclsh` напечатает `start` и `12` и только
потом остановится на последней строке. После приглашения `dgx_tclsh`
компилирует каждую строку отдельно, поэтому там неизвестная команда — это
ошибка при выполнении строки, как в `tclsh`.

`dgx_tclsh` знает только встроенные команды. Для `gpio` и других команд на
C нужна программа, которая их добавит. `make -C examples/tcl_host run`
запускает такую программу: термостат на Tcl, которому программа на C даёт
свои команды, структуру, объект и события. Часы у неё условные, поэтому
десять секунд работы скрипта проходят мгновенно. Заканчивается запуск
ошибкой:

```
10.000 done in 10000 ms
10.000 can't set "settings(target)": 200 is out of the range of int8, -128 to 127
error in thermostat.tcl, line 45:
can not find room named "&cellar"
    while executing
"room heat &cellar on"
    (file "thermostat.tcl" line 45)
the scripts held 4464 bytes at most
```

Последняя строка скрипта ошибочна нарочно: она показывает, как программа
узнаёт об ошибке скрипта. В ней названа комната, которую программа скрипту
не давала; на ней скрипт заканчивается, а функция ошибок программы
получает сообщение, файл, строку и цепочку вызовов. Остальной вывод разобран в
[README примера](../examples/tcl_host/README.md).

## Консоль на плате

[tcl_console](../examples/tcl_console) — прошивка для CYD
(ESP32-2432S028R), которая принимает Tcl, набранный в последовательном
порту. Она прошивается как есть, без единой своей строки. В оболочке
с активированным ESP-IDF:

```sh
idf.py create-project-from-example "jef-sure/dgx:tcl_console"
cd tcl_console
idf.py set-target esp32
idf.py flash monitor
```

После журнала запуска появляется приглашение, и в `idf.py monitor`:

```
% led green
% after 0 {blink blue 5}
after#0
% gpio get 0
1
% set e {3 * 4}; expr $e
12
% nosuch
console:1: invalid command name "nosuch"
```

`led` и `blink` — процедуры, которые программа при запуске скомпилировала
из строки. `after 0 {blink blue 5}` запускает скрипт в фоне: он пять раз
мигает светодиодом, пока консоль принимает следующие команды. Ctrl-C
прерывает выполняющуюся команду. Строка компилируется так же, как строка
после приглашения `dgx_tclsh`: неизвестная команда — ошибка при
выполнении, а `expr $e` без фигурных скобок работает, как в `tclsh`.
Сеанс подлиннее — в [README примера](../examples/tcl_console/README.md).

Так прошивка умеет потому, что в ней есть компилятор:
`CONFIG_DGX_TCL_COMPILER=y` — пункт «Compile Tcl on the chip: console,
scripts loaded at run time» под `DGX_ENABLE_TCL` в меню DGX — кладёт в
прошивку тот же код, что в `dgx_tclc`. Тогда прошивка компилирует и текст,
пришедший по ходу работы:

- скрипт, который есть у программы в виде строки, прочитанный из файла или
  из сети: `dgx_tcl_compile()` компилирует и загружает его,
  `dgx_tcl_start()` запускает;
- строки, набранные в последовательном порту, через консоль;
- текст `eval` и других команд, которые получают код, собранный во время
  работы скрипта, — так же, как его принимает `tclsh`.

В `main/main.c` примера консоль занимает три строки на C, и её цикл заодно
выполняет скрипты:

```c
static dgx_tcl_console_t console;
dgx_tcl_console_init(&console, &tcl, 0);
for (;;) dgx_tcl_console_step(&console, 1000, -1);
```

Кроме того, пример ставит драйвер UART консоли: его буфер хранит то, что
набрано, пока работают скрипты.

Компилятор стоит 110 КБ flash на ESP32 (ESP-IDF 6.1, `-Os`), и прошивка
оставляет у себя все встроенные команды: строка, набранная позже, может
вызвать любую. Компиляция занимает стек задачи, которая выполняет скрипты:
`eval` текста, где `if` или `try` вложены восемь раз, — до 11 КБ всей
задачи с `-O2`; пример даёт своей задаче 12 КБ. Сколько стека нужно другим
текстам, сказано в [C API: Стек](tcl-c-api-ru.md#стек).

## Своя первая прошивка

Своя прошивка начинается с копии [tcl_hello](../examples/tcl_hello). Всю
работу в ней делает скрипт `main/hello.tcl`, а `main/main.c` только
настраивает интерпретатор и запускает его, так что новая прошивка — это
новый `hello.tcl`. Если прошить пример как есть, он мигает светодиодом
CYD и по каждому нажатию кнопки BOOT берёт следующий цвет; что он
печатает, сказано в его README.

```sh
idf.py create-project-from-example --path ~/blink "jef-sure/dgx:tcl_hello"
cd ~/blink
```

DGX возьмётся из ESP Component Registry. Чтобы собирать со своей копией
репозитория, добавьте её путь к записи `jef-sure/dgx` в
`main/idf_component.yml`: `override_path: "/path/to/esp32-component-dgx"`.
Проект:

```
blink/
    CMakeLists.txt
    sdkconfig.defaults
    main/
        CMakeLists.txt
        idf_component.yml
        main.c
        hello.tcl
```

`CMakeLists.txt` — как у любого проекта ESP-IDF; имя в `project()`,
`dgx_tcl_hello`, — это имя файла прошивки, его можно поменять.

`sdkconfig.defaults` без комментариев:

```
CONFIG_DGX_ENABLE_TCL=y
CONFIG_ESPTOOLPY_FLASHSIZE_4MB=y
CONFIG_ESP_DEFAULT_CPU_FREQ_MHZ_240=y
CONFIG_FREERTOS_HZ=1000
CONFIG_ESP_MAIN_TASK_STACK_SIZE=8192
```

- Интерпретатор по умолчанию выключен. `DGX_ENABLE_TCL` — это пункт
  «Enable the Tcl interpreter» в меню DGX в `menuconfig`.
- Flash и частота CYD: 4 МБ, 240 МГц.
- Тик FreeRTOS в 1 мс. При стандартных 100 Гц всё, что ждёт по тикам, в
  том числе `vTaskDelay()` в C, ждёт с шагом 10 мс. Паузы скриптов от тика
  не зависят.
- 8 КБ стека для `app_main`, которая выполняет скрипты: столько получает
  задача, работающая с DGX, во всех примерах.

`main/CMakeLists.txt` регистрирует компонент и запрашивает скрипт:

```cmake
idf_component_register(SRCS "main.c")
dgx_tcl_need(hello.tcl)
```

`dgx_tcl_need()` пишется после `idf_component_register()`. По этому запросу
сборка компилирует `hello.tcl` в модуль байт-кода и вкладывает его в
прошивку под именем `dgx_asset_hello`, а его длину — в
`dgx_asset_hello_size`; оба объявлены в `dgx_assets.h`. Модуль называется
по своему первому файлу.

Скрипт сборка компилирует на компьютере программой `dgx_tclc`, а её
сначала собирает из исходников DGX компилятором C компьютера: `cc` или
тем, что назван в `CC`, а в Windows — `gcc`. Этот компилятор нужен любой
прошивке с `DGX_ENABLE_TCL`, даже без `dgx_tcl_need()`: свои команды
`gpio` и `dgx` DGX описывает в файлах, которые читает `dgx_tclc`. В Linux
и macOS он обычно есть, gcc или clang. В простой установке ESP-IDF под
Windows его нет: `gcc` даёт MinGW-w64, например из MSYS2, и он должен
быть в PATH.

Теперь сам скрипт. Замените `main/hello.tcl` таким, который мигает
красным светодиодом и пишет в последовательный порт:

```tcl
# the red LED of the CYD, on GPIO 4, lights while the pin is low
set led 4
gpio set $led 1          ;# high first: the LED stays dark when the pin becomes an output
gpio mode $led output

puts "hello from Tcl"
set blinks 0
while {1} {
    gpio set $led 0      ;# on for 0.1 s
    after 100
    gpio set $led 1      ;# off for 0.9 s
    after 900
    incr blinks
    if {$blinks % 10 == 0} {
        puts "$blinks blinks"
    }
}
```

`main.c` остаётся как есть. Сборка и прошивка — из папки проекта:

```sh
idf.py set-target esp32
idf.py flash monitor
```

Красный светодиод загорается раз в секунду на 0,1 с. После журнала запуска
в порту появляется приветствие, а затем строка каждые десять секунд:

```
hello from Tcl
10 blinks
20 blinks
```

Сборка проверяет скрипт по описаниям команд, которые он вызывает. Если в
строке 9 написать `gpio sett`, она остановится:

```
main/hello.tcl:9: unknown or ambiguous subcommand "sett": must be get, mode, on, set, or wait
```

В прошивке остаются только те команды, которые вызывают её скрипты, а
набор `gpio` добавляет `dgx_tcl_init()`, потому что `hello.tcl` его
вызывает.

## Что делает main.c

`main/main.c` примера без комментария в начале:

```c
#include "dgx_assets.h"
#include "dgx_tcl.h"
#include "dgx_tcl_freertos.h"
#include "driver/gpio.h"
#include "esp_heap_caps.h"
#include "esp_log.h"

void app_main(void)
{
    static dgx_tcl_memory_t memory = DGX_TCL_MEMORY_HEAP(16 * 1024); /* at most 16 KB of the common heap */
    static dgx_tcl_queue_t  events;
    static dgx_tcl_t        tcl;
    static dgx_tcl_unit_t   hello;

    ESP_LOGI("tcl_hello", "%u bytes of heap free", (unsigned)heap_caps_get_free_size(MALLOC_CAP_8BIT));
    /* the interrupts of the pins, which gpio wait and gpio on turn on: the service is the program's choice for the whole chip */
    ESP_ERROR_CHECK(gpio_install_isr_service(0));
    /* where the interrupts put the events of the pins for the scripts */
    if (dgx_tcl_queue_init(&events, 16) != DGX_TCL_OK) return;
    /* the clock of esp_timer, puts on the serial port, errors in the log */
    dgx_tcl_config_t config = dgx_tcl_config_default(&memory);
    config.queue            = &events;
    config.stack_cells      = 128; /* the stack of each script, 1 KB; 256 cells without this line */
    if (dgx_tcl_init(&tcl, &config) != DGX_TCL_OK) return;
    if (dgx_tcl_load(&tcl, dgx_asset_hello, dgx_asset_hello_size, &hello) != DGX_TCL_OK) return;
    if (dgx_tcl_start(&tcl, &hello, 0) != DGX_TCL_OK) return;
    /* the scripts run while the task waits for their time or for an event */
    for (;;)
        dgx_tcl_step_wait(&tcl, 1000, -1);
}
```

- Память. Скрипты берут память из общей кучи, не больше 16 КБ; сверх
  этого скрипт получает ошибку `out of memory`. Переменная `memory`
  статическая: интерпретатор пользуется ею, пока жив.
- Часы, вывод и ошибки даёт `dgx_tcl_config_default()` из
  `dgx_tcl_freertos.h` — готовая конфигурация для чипа. Часы в ней —
  `esp_timer_get_time()`, по ним считают `uptime` и паузы. Текст `puts`
  уходит в стандартный вывод, то есть в последовательный порт, который
  открывает `idf.py monitor`. Каждая ошибка, которую не перехватил ни один
  скрипт, попадает в журнал через `ESP_LOGE()` с меткой `tcl`: файл и
  строка, сообщение и цепочка вызовов в том виде, как её пишет `errorInfo`
  в Tcl. Конфигурация — обычная структура, функция возвращает её по
  значению, и программа меняет в ней то, что хочет иначе.
- События. `gpio on` и `gpio wait` из исходного `hello.tcl` будят
  прерывания выводов, а те кладут свои события в очередь. Очередь на 16
  событий программа создаёт через `dgx_tcl_queue_init()` и передаёт в
  `config.queue`. Ещё она ставит службу прерываний GPIO,
  `gpio_install_isr_service(0)`: служба одна на весь чип. Готовая
  конфигурация не делает ни того ни другого: сколько событий может ждать
  и с какими флагами ставить службу, решает программа. Скрипту, который
  только мигает, события не нужны, и эти две строки ему не мешают.
- `stack_cells` — стек каждого скрипта в ячейках по 8 байт.
- `dgx_tcl_load()` проверяет весь модуль до того, как что-либо из него
  выполнится. `dgx_tcl_start()` запускает его скрипт верхнего уровня; 0
  означает размер стека из конфигурации.
- Цикл. `dgx_tcl_step_wait()` выполняет скрипты, пока каждый не встанет на
  паузу или не закончится, и спит до срока ближайшего или до события. 1000
  ограничивает один вызов тысячей шагов скриптов: если у задачи в цикле
  есть и другая работа, она дождётся своей очереди, даже когда скрипт не
  делает пауз. -1 снимает ограничение со сна.

Цикл написан в программе, а не спрятан в DGX, потому что задача
принадлежит программе: её стек, приоритет, ядро и то, что ещё она делает
между шагами. Задача, которая ещё и рисует, передаёт время своего кадра и
рисует после каждого вызова:

```c
for (;;) {
    dgx_tcl_step_wait(&tcl, 1000, 20);
    draw_frame();
}
```

[tcl_draw](../examples/tcl_draw) настраивает дисплей CYD, даёт его своему
скрипту и выполняет его в таком же цикле.

## Своя команда на C

Команда на C состоит из двух частей: строки в файле описаний `.tcmd` и
функции на C. Всё остальное делается по описанию: разбор слов, проверка
чисел и опций, сообщения `wrong # args` и проверка скриптов при сборке.

Пусть команда `heap` возвращает свободную память кучи в байтах, а с
`-largest` — самый большой свободный блок. `main/board.tcmd`:

```tcl
# команды платы; их функции — в board.c
command heap {-largest}
```

`{-largest}` — флаг, опция без значения; в C она приходит как `bool`.
`main/board.c`:

```c
#include "esp_heap_caps.h"
#include "board_tcl.h" /* его делает сборка из board.tcmd */

/* heap: свободные байты кучи; heap -largest: самый большой свободный блок */
dgx_tcl_status_t tcl_board_heap(dgx_tcl_call_t *call, bool largest)
{
    const size_t bytes = largest ? heap_caps_get_largest_free_block(MALLOC_CAP_8BIT) : heap_caps_get_free_size(MALLOC_CAP_8BIT);
    return dgx_tcl_return_int(call, (int32_t)bytes);
}
```

Имя функции составляется из `tcl_`, имени файла, `_` и имени команды,
если строка `prefix` в файле не задаёт другое начало. Сборка делает
`board_tcl.h` с её прототипом:

```c
/* heap ?-largest? */
dgx_tcl_status_t tcl_board_heap(dgx_tcl_call_t *call, bool largest);
```

`main/CMakeLists.txt` добавляет файл на C и объявляет файл описаний:

```cmake
idf_component_register(SRCS "main.c" "board.c")
dgx_tcl_commands(board.tcmd)
dgx_tcl_need(hello.tcl)
```

Скрипт вызывает `heap`, как любую другую команду, например в строке 6
`hello.tcl`:

```tcl
puts "hello from Tcl, [heap] bytes of heap free"
```

`main.c` не меняется: новый набор добавляет `dgx_tcl_init()`, потому что
скрипт вызывает одну из его команд. Каждый вызов сборка сверяет с
описанием: `heap 1` остановит её с `wrong # args: should be
"heap ?-largest?"`, а `heap -biggest` — с
`bad option "-biggest": must be -largest`.

Слова других видов (целые числа, числа с плавающей точкой, списки,
перечисления, обработчики, ссылки на объекты C), результаты и ошибки, паузы
и события описаны в [C API](tcl-c-api-ru.md).

## Что дальше

- [Основы Tcl](tcl-basics-ru.md): язык по урокам, каждый пример проверен в
  `dgx_tclsh`.
- [Полное руководство](tcl-reference-ru.md): все команды, отличия от
  Tcl 8.6, ошибки, которые ловятся при сборке.
- [C API](tcl-c-api-ru.md): интерпретатор, модули, память, события,
  команды и классы на C, компилятор на плате.
- Примеры:
  - [tcl_hello](../examples/tcl_hello): светодиод и кнопка BOOT на CYD,
    `gpio`, `after next`, обработчик вывода и `uptime`;
  - [tcl_draw](../examples/tcl_draw): скрипт рисует на дисплее CYD
    командами `dgx`;
  - [tcl_flip_clock](../examples/tcl_flip_clock): целое устройство в
    скрипте, перекидные часы с Wi-Fi и страницей настроек, на CYD;
  - [tcl_console](../examples/tcl_console): компилятор на плате и консоль в
    последовательном порту CYD;
  - [tcl_host](../examples/tcl_host): на компьютере программа на C
    выполняет скрипт, которому даёт свои команды, структуру, объект и
    события.
