# Основы Tcl

[English version](tcl-basics-en.md)

*Для кого: для программиста, который знает C и не писал на Tcl, или знает
Tcl по `tclsh` и хочет увидеть, чем от него отличается DGX. Уроки идут в
том же порядке, что в учебниках Tcl, и примеры к каждому выполняются на
компьютере.*

Примеры выполняются в `dgx_tclsh` — это Tcl из DGX на компьютере; как его
собрать, рассказано в разделе [Как начать](tcl-start-ru.md). Пример
сохраняется в файл и запускается так:

```sh
examples/tcl_host/build-host/dgx_tclsh lesson.tcl
```

или его строки набираются после приглашения `dgx_tclsh`, запущенного без
файла. После каждого примера показано, что он печатает. В `tclsh` 8.6 тот
же файл печатает то же самое, если в уроке не сказано иное.

Файл компилируется целиком до выполнения, так же как сборка прошивки
компилирует скрипт. Поэтому часть ошибок, которые `tclsh` находит, только
дойдя до них, например неизвестная команда, в `dgx_tclsh` останавливает
файл раньше, чем выполнится его первая строка, и сообщение начинается с
файла и строки: `lesson.tcl:6: invalid command name "aera"`. После
приглашения каждая строка компилируется отдельно, и такая ошибка случается
при выполнении строки, как в `tclsh`. Ошибка, найденная во время
выполнения файла, печатается с тем же `файл:строка:` впереди, а за ней
идёт цепочка вызовов, как её печатает `tclsh`.

1. [Команды и вывод](#1-команды-и-вывод)
2. [Переменные](#2-переменные)
3. [Подстановки и группировка](#3-подстановки-и-группировка)
4. [Выражения и числа](#4-выражения-и-числа)
5. [Условия](#5-условия)
6. [Циклы](#6-циклы)
7. [Процедуры](#7-процедуры)
8. [Области видимости](#8-области-видимости)
9. [Списки](#9-списки)
10. [Строки](#10-строки)
11. [Словари](#11-словари)
12. [Структуры](#12-структуры)
13. [Константы и перечисления](#13-константы-и-перечисления)
14. [Ошибки](#14-ошибки)
15. [Время и паузы](#15-время-и-паузы)
16. [Классы и объекты](#16-классы-и-объекты)
17. [Чем DGX отличается от tclsh](#17-чем-dgx-отличается-от-tclsh)

## 1. Команды и вывод

Скрипт на Tcl — это последовательность команд. Команда — строка из слов,
разделённых пробелами: первое слово называет команду, остальные — её
аргументы. Команду заканчивает и точка с запятой, так что две команды
могут стоять в одной строке.

```tcl
puts "Hello, world"
puts -nonewline "one, "
puts "two"
puts three; puts four    ;# две команды в одной строке
# комментарий идёт до конца строки
puts stdout "to the standard output"
```

```
Hello, world
one, two
three
four
to the standard output
```

- `puts` печатает свой аргумент и перевод строки; `-nonewline` убирает
  перевод строки.
- `#` начинает комментарий только там, где могла бы начаться команда.
  Чтобы написать комментарий после команды в той же строке, перед ним
  нужна точка с запятой: `;#`.
- `puts stdout текст` и `puts stderr текст` указывают канал. В прошивке
  оба уходят в функцию вывода, которую программа передала интерпретатору,
  обычно в последовательный порт. Файлов нет.

**Попробуйте:** напечатать две строки одной командой `puts`, разделив их
`\n`.

## 2. Переменные

`set имя значение` создаёт или меняет переменную, а `$имя` заменяется её
значением. Объявлять переменную не нужно, и типа у неё нет: любое значение
— строка, а как её читать, решает команда, которая её получила.

```tcl
set name Anna
set count 3
puts "$name has $count apples"
incr count
incr count 10
append name " Smith"
puts "$name: $count"
puts [set count]
puts "${count}th apple"
unset count
puts [info exists count]
```

```
Anna has 3 apples
Anna Smith: 14
14
14th apple
0
```

- `set имя` без значения возвращает значение.
- `incr` прибавляет целое число, 1 по умолчанию; `append` дописывает текст
  в конец.
- `${count}` показывает, где кончается имя: `$countth` искал бы переменную
  `countth`.
- `unset` удаляет переменную, `info exists` проверяет, есть ли она.
  Чтение несуществующей переменной — ошибка:
  `can't read "y": no such variable`.

Внутри интерпретатора значение хранится в том виде, в каком его
использовали последний раз. Число, которым считает цикл, так и остаётся
числом и не превращается в текст и обратно.

**Попробуйте:** досчитать до 3 с помощью `incr`, печатая счёт после
каждого шага.

## 3. Подстановки и группировка

Перед выполнением команды в её словах делаются подстановки четырёх видов:

- `$имя` заменяется значением переменной;
- `[скрипт]` заменяется результатом скрипта;
- `$(выражение)` заменяется значением выражения; в `tclsh` такой записи
  нет;
- последовательность с обратной косой чертой заменяется символом, который
  она обозначает: `\n`, `\t`, `\$`, `\[`, `\u0416`.

Двойные кавычки собирают текст с пробелами в одно слово, и подстановки
внутри них делаются. Фигурные скобки собирают слово вообще без подстановок.

```tcl
set x 5
puts "x is $x, the next is $($x + 1)"
puts {x is $x, the next is $($x + 1)}
puts "a tab:\tand a dollar: \$x"
set s "two words"
puts [string length $s]
set items {b c}
puts [list a $items d]
puts [list a {*}$items d]
```

```
x is 5, the next is 6
x is $x, the next is $($x + 1)
a tab:	and a dollar: $x
9
a {b c} d
a b c d
```

- Подстановка делается один раз, и её результат повторно не разбирается.
- Подстановка никогда не делит слово: в `$s` есть пробел, но для
  `string length` это всё равно один аргумент.
- `{*}` перед словом превращает каждый элемент его значения, списка, в
  отдельное слово.
- В фигурных скобках команде передаётся код: тела `if`, `while` и `proc`
  пишутся в скобках, и компилятор компилирует их на месте.

Весь синтаксис — двенадцать правил со страницы руководства
[Tcl(n)](https://www.tcl-lang.org/man/tcl8.6/TclCmd/Tcl.htm), и DGX им
следует, добавляя к ним `$(выражение)`.

**Попробуйте:** напечатать `$(2 + 2)` один раз в двойных кавычках,
другой — в фигурных скобках.

## 4. Выражения и числа

`expr` вычисляет выражение. Операции те же, что в C, плюс `**` —
возведение в степень, `eq` и `ne` — сравнение строк, `in` и `ni` — поиск
элемента в списке.

```tcl
set x 7
puts [expr {$x * 2 + 1}]
puts [expr {$x / 2}]
puts [expr {$x / 2.0}]
puts [expr {-$x / 2}]
puts [expr {-$x % 2}]
puts [expr {2 ** 10}]
puts [expr {0x10 + 0b101}]
puts [expr {max(3, $x, 4)}]
puts [expr {$x > 3 && $x < 10}]
puts [expr {$x == 7 ? "seven" : "other"}]
puts [expr {"b" in {a b c}}]
```

```
15
3
3.5
-4
1
1024
21
7
1
seven
1
```

- Целочисленное деление округляет вниз, а остаток получает знак делителя:
  `-7 / 2` равно -4, `-7 % 2` равно 1, тогда как в C будет -3 и -1. Таково
  правило Tcl.
- Целое и число с плавающей точкой дают число с плавающей точкой:
  `7 / 2.0` равно 3.5.
- Функции: `abs`, `int`, `round`, `double`, `floor`, `ceil`, `sqrt`,
  `exp`, `log`, `log10`, `sin`, `cos`, `tan`, `asin`, `acos`, `atan`,
  `atan2`, `pow`, `fmod`, `hypot`, `min`, `max`, `bool`, `rand`, `srand` и
  пять функций самой DGX: `float`, то же, что `double`, `bits`,
  `smoothstep`, `muldiv` и `int64_t`.

**Короткая запись.** `$($x * 2 + 1)` — то же, что
`[expr {$x * 2 + 1}]`, и работает так же быстро. `tclsh` её не знает,
поэтому скрипт, который должен выполняться и там, пишется с `expr`.

```tcl
set x 7
set y $($x * 2 + 1)
puts "$y $($y / 2)"
```

```
15 7
```

**Фигурные скобки.** Выражение пишется в фигурных скобках:
`expr {$x + 1}`. Без них Tcl делает подстановку в тексте дважды и
вычисляет его медленнее. В файле для DGX выражение с подстановкой без
скобок не компилируется:

```tcl
set a 2
puts [expr $a + 1]
```

```
lesson.tcl:2: expression of "expr" must be in braces or have no substitution
```

То же правило — для условий `if`, `while` и `for`. После приглашения
`dgx_tclsh` и в консоли прошивки такое выражение работает, как в `tclsh`.

**Числа.** Здесь DGX сильнее всего отличается от `tclsh`, потому что чипы
ESP32 считают в 32 битах, и у большинства из них нет аппаратного `double`:

- Целое число занимает 32 бита, от -2147483648 до 2147483647. Результат,
  который не помещается, — это ошибка `integer overflow`, а не число с
  другого конца диапазона. В `tclsh` 8.6 целые числа любой длины, и здесь
  он напечатает 0 и 2147483648. Для чисел побольше, например времени в
  микросекундах, есть [целые в 64 бита](tcl-reference-ru.md#целые-в-64-бита),
  `[int64_t $n]`:

  ```tcl
  set big 2147483647
  puts [catch {expr {$big + 1}} msg]
  puts $msg
  ```

  ```
  1
  integer overflow
  ```

- Число с плавающей точкой — это `float` из C, 32 бита, около 7 значащих
  цифр. Его текст — самая короткая запись, которая читается обратно в тот
  же `float`. `tclsh` считает в `double` и напечатает 33.333333333333336,
  1.4142135623730951, 0.30000000000000004 и 123456789.0:

  ```tcl
  puts [expr {100.0 / 3}]
  puts [expr {sqrt(2)}]
  puts [expr {0.1 * 3}]
  puts [expr {123456789.0}]
  ```

  ```
  33.333332
  1.4142135
  0.3
  123456790.0
  ```

- Ноль в начале не делает число восьмеричным: `010` — это 10, как в
  Tcl 9. `expr {010 + 1}` даёт 11 в DGX и 9 в `tclsh` 8.6.

**Сравнения.** `==` и `!=` сравнивают числа как числа, а всё остальное —
как строки. `<`, `>`, `<=` и `>=` принимают только числа, и строка, которая
не число, — ошибка:

```tcl
set a apple
set b banana
puts [expr {$a < $b}]
```

```
lesson.tcl:3: can't use non-numeric string as operand of "<"
    while executing
"expr {$a < $b}"
    invoked from within
"puts [expr {$a < $b}]"
    (file "lesson.tcl" line 3)
```

`tclsh` 8.6 напечатает 1, сравнив две строки. Чтобы упорядочить строки, в
DGX есть `lt`, `gt`, `le` и `ge`, как в Tcl 9; `tclsh` 8.6 их не знает.
`eq` и `ne` всегда сравнивают строки:

```tcl
puts [expr {"10" == "10.0"}]
puts [expr {"10" eq "10.0"}]
puts [expr {"apple" lt "banana"}]
puts [expr {"10" lt "9"}]
```

```
1
0
1
1
```

**Биты.** `&`, `|`, `^`, `~`, `<<` и `>>` работают с числами со знаком,
как в Tcl. Для регистров и масок в DGX есть `<<<` и `>>>`: они сдвигают
все 32 бита как число без знака; в `tclsh` таких операций нет:

```tcl
set mask [expr {1 <<< 31}]
puts $mask
puts [format %x $mask]
puts [expr {-1 >>> 28}]
```

```
-2147483648
80000000
15
```

**Попробуйте:** вычислить `2 ** 31`, а потом `2.0 ** 31`.

## 5. Условия

`if` получает условие — выражение в фигурных скобках — и тело, которое
выполняется, если условие истинно; `elseif` и `else` добавляют ветви.

```tcl
foreach t {12 21 30} {
    if {$t < 18} {
        puts "$t: cold"
    } elseif {$t > 25} {
        puts "$t: hot"
    } else {
        puts "$t: fine"
    }
}
```

```
12: cold
21: fine
30: hot
```

Число истинно, если оно не ноль. Слова `true`, `yes` и `on` — истина,
`false`, `no` и `off` — ложь, в любом регистре:

```tcl
foreach v {1 0 yes no on off true false 5} {
    puts -nonewline "$v:[expr {$v ? "T" : "F"}] "
}
puts ""
```

```
1:T 0:F yes:T no:F on:T off:F true:T false:F 5:T 
```

`switch` сравнивает строку с образцами и выполняет тело первого
подходящего. Если вместо тела стоит `-`, выполняется тело следующего
образца, а `default` подходит к чему угодно. С `-glob` образцы могут
содержать `*` и `?`, а `--` заканчивает опции, чтобы значение,
начинающееся с минуса, не приняли за опцию:

```tcl
foreach cmd {start stop status reboot} {
    switch $cmd {
        start -
        stop    { puts "$cmd: the motor" }
        status  { puts "$cmd: all is well" }
        default { puts "$cmd: unknown command" }
    }
}
foreach file {main.c util.h notes.txt} {
    switch -glob -- $file {
        *.c     { puts "$file: C source" }
        *.h     { puts "$file: header" }
        default { puts "$file: something else" }
    }
}
```

```
start: the motor
stop: the motor
status: all is well
reboot: unknown command
main.c: C source
util.h: header
notes.txt: something else
```

Регулярных выражений в DGX нет, поэтому `switch -regexp` не
компилируется: `switch -regexp is not supported`.

**Попробуйте:** `switch`, который превращает `mon` … `sun` в 1 … 7.

## 6. Циклы

`while` повторяет тело, пока условие истинно; у `for` есть ещё начало и
шаг; `foreach` перебирает элементы списка по одному или по нескольку,
а также элементы нескольких списков параллельно.

```tcl
set i 0
while {$i < 3} {
    puts "while $i"
    incr i
}
for {set i 10} {$i > 0} {incr i -4} {
    puts "for $i"
}
foreach {name pin} {red 4 green 16 blue 17} {
    puts "$name on GPIO $pin"
}
foreach a {1 2 3} b {x y z} {
    puts -nonewline "$a$b "
}
puts ""
```

```
while 0
while 1
while 2
for 10
for 6
for 2
red on GPIO 4
green on GPIO 16
blue on GPIO 17
1x 2y 3z 
```

`continue` переходит к следующему повтору, `break` выходит из цикла.
`lmap` — это `foreach`, который собирает результаты тела в список; повтор,
закончившийся `continue`, в список ничего не добавляет:

```tcl
foreach n {1 2 3 4 5 6 7 8 9} {
    if {$n % 2} continue
    if {$n > 6} break
    puts -nonewline "$n "
}
puts ""
puts [lmap n {1 2 3 4} {expr {$n * $n}}]
puts [lmap n {1 2 3 4 5 6} {if {$n % 2} continue; set n}]
```

```
2 4 6 
1 4 9 16
2 4 6
```

**Попробуйте:** таблицу умножения от 1 до 5 из двух вложенных `for`.

## 7. Процедуры

`proc` определяет процедуру: имя, параметры и тело. Результат процедуры —
значение `return` или результат последней команды тела.

```tcl
proc area {w h} {
    expr {$w * $h}
}
puts [area 3 4]

proc greet {name {greeting Hello}} {
    return "$greeting, $name!"
}
puts [greet Anna]
puts [greet Anna Hi]

proc total {args} {
    set sum 0
    foreach v $args {incr sum $v}
    return $sum
}
puts [total]
puts [total 1 2 3 4]

proc fact {n} {
    if {$n <= 1} {return 1}
    expr {$n * [fact [expr {$n - 1}]]}
}
puts [fact 10]
puts [info args greet]
```

```
12
Hello, Anna!
Hi, Anna!
0
10
3628800
name greeting
```

- У параметра, записанного как `{имя значение}`, есть значение по
  умолчанию.
- `args` последним параметром получает все оставшиеся аргументы списком.
- Вызов с неверным числом аргументов — ошибка при выполнении, как в Tcl:
  `wrong # args: should be "area w h"`.

Встроенные команды в DGX переопределить нельзя. В `tclsh` скрипт может
определить `proc set`, а здесь такой файл не компилируется:

```
lesson.tcl:1: "set" is a core command and cannot be redefined
```

Благодаря этому компилятор встраивает встроенные команды прямо в
байт-код.

`tailcall` завершает процедуру и вызывает вместо неё другую команду. Вызов
занимает место процедуры на стеке, поэтому цепочка таких вызовов —
например, состояния, которые передают управление друг другу, — работает,
не наращивая стек:

```tcl
proc countdown {n} {
    puts -nonewline "$n "
    if {$n == 0} {return done}
    tailcall countdown [expr {$n - 1}]
}
puts [countdown 5]
```

```
5 4 3 2 1 0 done
```

**Попробуйте:** процедуру `clamp {x lo hi}`, которая удерживает `x` между
`lo` и `hi`.

## 8. Области видимости

Переменные верхнего уровня скрипта глобальные. Переменные процедуры
локальные и пропадают, когда процедура завершается. `global имя` делает имя в
процедуре глобальной переменной, а `$::имя` достаёт глобальную переменную
и без этого:

```tcl
set count 0
proc local {} {
    set count 100
    return $count
}
puts "[local] $count"

proc add {n} {
    global count
    incr count $n
}
add 5
add 7
puts $count

proc show {} {
    return "count is $::count"
}
puts [show]
```

```
100 0
12
count is 12
```

`upvar` даёт локальное имя переменной вызывающего — так процедура меняет
переменную, переданную ей по имени. `uplevel` выполняет скрипт в
переменных вызывающего; `#0` — глобальный уровень:

```tcl
proc swap {aName bName} {
    upvar 1 $aName a $bName b
    set t $a
    set a $b
    set b $t
}
set x 1
set y 2
swap x y
puts "$x $y"

proc job {} {
    uplevel #0 {incr jobs}
}
set jobs 0
job
job
puts $jobs
```

```
2 1
2
```

Пространств имён в DGX нет: имя с `::` внутри, например `app::count`, не
компилируется (`namespaces are not supported`), а `::имя` — просто
глобальное имя. Команды библиотеки вместо этого различаются первым словом:
`gpio set`, `dgx line`.

**Попробуйте:** процедуру `calls`, которая считает свои вызовы в
глобальной переменной и возвращает счёт.

## 9. Списки

Список — это строка, слова которой — его элементы. Элемент с пробелами
пишется в фигурных скобках, пустой — как `{}`.

```tcl
set pins {4 16 17}
puts [llength $pins]
puts [lindex $pins 0]
puts [lindex $pins end]
puts [lrange $pins 1 end]
lappend pins 21
puts $pins
puts [linsert $pins 1 2]
puts [lreplace $pins 1 2 X]
puts [lsearch $pins 17]
```

```
3
4
17
16 17
4 16 17 21
4 2 16 17 21
4 X 21
2
```

`list` собирает список из своих аргументов и сам ставит скобки, где они
нужны. Списки бывают вложенными; `lindex` и `lset` принимают по индексу на
каждый уровень:

```tcl
set l [list a {b c} "d e" {}]
puts $l
puts [llength $l]
puts [lindex $l 1]
set m {{1 2} {3 4}}
puts [lindex $m 1 0]
lset m 1 0 30
puts $m
```

```
a {b c} {d e} {}
4
b c
3
{1 2} {30 4}
```

Сортировка, склейка, разбиение:

```tcl
puts [lsort {pear apple fig}]
puts [lsort {5 30 100 8}]
puts [lsort -integer {5 30 100 8}]
puts [lsort -integer -decreasing -unique {5 30 5 8}]
puts [join {192 168 1 10} .]
puts [split "a,b,,c" ,]
lassign {10 20 30} first second
puts "$first $second"
puts [lreverse {1 2 3}]
puts [lrepeat 3 x]
puts [concat {a b} {c d} e]
```

```
apple fig pear
100 30 5 8
5 8 30 100
30 8 5
192.168.1.10
a b {} c
10 20
3 2 1
x x x
a b c d e
```

`lsort` сравнивает строки, если `-integer` или `-real` не говорят иного,
поэтому `100` оказывается раньше `30`. `lsort -command` и `lsearch -regexp`
в DGX нет.

**Попробуйте:** из замеров `21.5 19 23.25 20` напечатать наименьший и
наибольший с помощью `lsort -real` и `lindex`.

## 10. Строки

У команды `string` на каждое действие своя подкоманда:

```tcl
set s "Hello, World"
puts [string length $s]
puts [string index $s 0]
puts [string range $s 7 end]
puts [string toupper $s]
puts [string first o $s]
puts [string last o $s]
puts [string map {World Tcl} $s]
puts "<[string trim "  padded  "]>"
puts [string repeat - 10]
puts [string equal abc abc]
puts [string compare apple banana]
puts [string match {*.tcl} main.tcl]
puts [string is integer 42]
puts [string is integer 4.2]
```

```
12
H
World
HELLO, WORLD
4
8
Hello, Tcl
<padded>
----------
1
-1
1
1
0
```

Строки хранятся в UTF-8, и `string length`, `index` и `range` считают
символы, а не байты:

```tcl
puts [string length "Привет"]
puts [string index "Привет" 1]
puts [string toupper "привет"]
```

```
6
р
ПРИВЕТ
```

Символ за пределами U+FFFF, например эмодзи, в DGX — один символ, как в
Tcl 9: `string length "a😀b"` равно 3, а `tclsh` 8.6 насчитает 4.

`format` собирает текст из значений по преобразованиям `%`, как `printf` в
C; `scan` читает значения из текста:

```tcl
puts [format "%5d|%-5s|%x" 42 ab 255]
puts [format "%s is %d years old" Anna 30]
puts [format "%.2f" 3.14159]
puts [format "%05.1f" 3.14159]
scan "12:34:56" "%d:%d:%d" h m s
puts "$h h $m min $s s"
puts [scan "temp 21.5" "temp %f"]
puts [scan "0x1F" %x]
```

```
   42|ab   |ff
Anna is 30 years old
3.14
003.1
12 h 34 min 56 s
21.5
31
```

Из 32-битных чисел следуют два отличия от `tclsh` 8.6: `format %x -1`
пишет 32 бита, `ffffffff`, а `tclsh` — 64, `ffffffffffffffff`; а
`format %.10f 0.1` показывает точность `float`, `0.1000000015`, где
`tclsh` даёт `0.1000000000`.

`string is` знает классы `integer`, `double`, `boolean`, `digit`, `alpha`,
`alnum`, `space`, `upper` и `lower`. Пустая строка подходит к любому
классу, как в Tcl, а с `-strict` не подходит: `string is integer ""` равно
1, `string is integer -strict ""` равно 0. Регулярных выражений, `regexp` и
`regsub`, нет: обычную работу делают `string match`, `string map`, `split`
и `scan`.

**Попробуйте:** превратить время `5:7:3` в `05:07:03` с помощью `scan` и
`format`.

## 11. Словари

Словарь — это список из ключей и значений: `red 4 green 16`. Читает и
меняет его команда `dict`:

```tcl
set led [dict create red 4 green 16 blue 17]
puts [dict get $led green]
puts [dict exists $led white]
dict set led white 21
puts [dict keys $led]
puts [dict size $led]
dict unset led white
dict for {color pin} $led {
    puts "$color -> $pin"
}
set counts {}
foreach word {a b a c a b} {
    dict incr counts $word
}
puts $counts
```

```
16
0
red green blue white
4
red -> 4
green -> 16
blue -> 17
a 3 b 2 c 1
```

`dict set`, `dict unset`, `dict incr`, `dict append` и `dict lappend`
меняют словарь в переменной и принимают по ключу на каждый уровень
вложенности:

```tcl
set cfg {wifi {ssid home pass secret} mqtt {host 10.0.0.2}}
puts [dict get $cfg wifi ssid]
dict set cfg mqtt port 1883
puts [dict get $cfg mqtt]
dict lappend log errors "no sensor"
dict lappend log errors timeout
puts $log
puts [dict merge {a 1 b 2} {b 3 c 4}]
puts [catch {dict get $cfg http} msg]
puts $msg
```

```
home
host 10.0.0.2 port 1883
errors {{no sensor} timeout}
a 1 b 3 c 4
1
key "http" not known in dictionary
```

Массивов в DGX нет. `array set colors {red 4}` не компилируется, потому
что команды `array` нет, а `set colors(red) 4` даёт ошибку
`can't set "colors(red)": no such variable (DGX has no arrays, use a dict or a list)`.
Словарь делает работу массива и при этом остаётся значением: его можно
передать в процедуру и вернуть из неё, а массив нельзя. Массив с
постоянным набором элементов заменяет структура — о ней следующий урок, а
длинный ряд чисел — [вектор](tcl-reference-ru.md#команды-vector).
`dict with`, `dict update`, `dict filter`, `dict map` и `dict info` в DGX
нет.

**Попробуйте:** посчитать слова в предложении с помощью `split` и
`dict incr`.

## 12. Структуры

`struct` — команда DGX, в `tclsh` её нет. Она объявляет структуру с
именованными полями, и имя структуры становится командой, которая создаёт
её значение. Поле читается и пишется как `$p(x)` и `set p(x) …`:

```tcl
struct point {x {y 0}}
set p [point 3]
puts $p(x)
puts $p
set p(y) 10
incr p(x)
puts $p
set q $p
set q(x) 0
puts "$p(x) $q(x)"
puts [dict get $p y]

proc moved {pt dx dy} {
    incr pt(x) $dx
    incr pt(y) $dy
    return $pt
}
set r [moved $p 1 1]
puts "$r(x),$r(y)"
```

```
3
x 3 y 0
x 4 y 10
4 0
10
5,11
```

- Команда структуры принимает значения полей по порядку. Поле, которому
  значение не дали, получает значение по умолчанию: пустую строку, если в
  объявлении не указано другое, как `{y 0}`.
- Структура — это значение: `set q $p` делает копию, процедура принимает
  и возвращает структуру, список хранит их.
- Её текст — словарь, `x 4 y 10`, поэтому её читают `dict get` и
  `dict for`.
- `incr`, `append` и `lappend` принимают поле так же, как переменную:
  `incr p(x)`.

```tcl
struct reading {sensor value {unit C}}
set all {}
lappend all [reading kitchen 21.5] [reading hall 19.0]
foreach r $all {
    puts "$r(sensor): $r(value) $r(unit)"
}
```

```
kitchen: 21.5 C
hall: 19.0 C
```

Структура в списке меняется на своём месте по пути: индекс элемента, точка
и поле.

```tcl
struct lamp {name {on 0}}
set room [list [lamp desk] [lamp shelf]]
set i 1
set room($i.on) 1
puts "$room($i.name) $room($i.on)"
puts $room
```

```
shelf 1
{name desk on 0} {name shelf on 1}
```

Путь может идти и дальше, `$cards(0.flaps.end.rush)`, через списки и
структуры любой вложенности. См. [Пути](tcl-reference-ru.md#пути) в
справочнике.

Обращение к полю, которого у структуры нет, — ошибка, как и лишние
значения:

```
can't read "p(z)": no such field in struct
too many values for struct "point": it has 2 fields, x and y
```

Программа на C может показать скриптам свою структуру, и они видят её как
переменную того же вида; опечатка в имени поля такой структуры находится
при сборке. См. [C API](tcl-c-api-ru.md).

**Попробуйте:** структуру `rect {x y w h}` и процедуру, которая возвращает
её площадь.

## 13. Константы и перечисления

`const` и `enum` — команды DGX.

**Константы.** `const имя значение` на верхнем уровне файла объявляет
константу. Компилятор подставляет её значение вместо `$имя` всюду, где файл
её читает, и в процедурах тоже, без `global`. Во время работы скрипта
константа памяти не занимает.

```tcl
const TICK_MS 20
const HZ [expr {1000.0 / $TICK_MS}]
const LED_PINS {4 16 17}
const DEBUG 0

proc ticks {seconds} {
    expr {$seconds * $HZ}
}
puts [ticks 3]
puts "a tick is $TICK_MS ms, [llength $LED_PINS] LEDs"
if {$DEBUG} {puts "debug output"}
```

```
150.0
a tick is 20 ms, 3 LEDs
```

- Значение пишется как есть или как `$(...)` из чисел и констант,
  объявленных раньше. Вычисляет его компилятор, и ошибка в нём
  останавливает сборку: `const "BIG": integer overflow`.
- `if {$DEBUG}` при `const DEBUG 0` решается при компиляции файла.
- Константу нельзя изменить: `set TICK_MS 30` не компилируется,
  `can't set "TICK_MS": variable is a constant`.
- `const` стоит только на верхнем уровне файла. Внутри процедуры это
  ошибка сборки `const stands only at the top level of a file`.

В Tcl 9 тоже есть команда `const`, но она делает переменную неизменяемой в
её собственной области видимости; в Tcl 8.6 такой команды нет.

**Перечисления.** Перечисление даёт имена числам, которые принимает
команда на C. Перечисление объявляется в файле описаний команды, а его
элементы задаются там же или в скрипте. Для лампы, `lamp.tcmd`:

```tcl
prefix lamp_
enum level {OFF 0} {DIM 30} {FULL 100}
enum scene file
command lamp level {l level}
command lamp scene {s scene}
```

Каждая строка файла описаний — команда Tcl. `prefix` — начало имён
функций C для команд: `lamp level` вызывает `lamp_level()`.
`command lamp level {l level}` описывает команду `lamp level` с одним
словом `l` вида `level` — перечисления, объявленного строкой выше. Весь
формат — в [C API: Файл описаний](tcl-c-api-ru.md#файл-описаний).

Элементы `level` перечислены в описании. Элементы `scene` задаёт каждый
файл скриптов, нумеруя их с 0 или с числа, записанного при элементе:

```tcl
enum scene night reading {party 10} movie
lamp level DIM          ;# функция на C получит 30
lamp scene reading      ;# 1
lamp scene movie        ;# 11
set l 55
lamp level $l           ;# число из переменной передаётся как есть: 55
```

Компилятор заменяет имя его числом. Имя, которого нет среди элементов,
останавливает сборку; если во второй строке написать `lamp level HALF`:

```
scene.tcl:2: bad level "HALF": must be OFF, DIM, or FULL
```

В `dgx_tclsh` команд на C нет, поэтому такой файл проверяется
компилятором: `examples/tcl_host/build-host/dgx_tclc -c lamp.tcmd
scene.tcl`. Как числа читает сторона на C — в [C API](tcl-c-api-ru.md).

**Попробуйте:** добавить в файл `const STEP 5` и использовать её в двух
процедурах без `global`.

## 14. Ошибки

`error` вызывает ошибку с сообщением. `catch` выполняет скрипт и
возвращает 0, если всё прошло, и 1 при ошибке; результат или сообщение
попадают в переданную ему переменную:

```tcl
if {[catch {expr {1 / 0}} msg]} {
    puts "caught: $msg"
}
puts [catch {set x 5} result]
puts $result
```

```
caught: divide by zero
0
5
```

`throw` вызывает ошибку с кодом — списком, по которому её может узнать
обработчик. `try` выполняет тело, ловит ошибки по коду через `trap` или
по виду через `on error` и в любом случае выполняет `finally`:

```tcl
proc check {v} {
    if {![string is integer -strict $v]} {
        error "not a number: $v"
    }
    if {$v < 0} {
        throw {APP RANGE} "negative: $v"
    }
    return $v
}
foreach v {5 -5 abc} {
    try {
        puts "ok: [check $v]"
    } trap {APP RANGE} {msg} {
        puts "range: $msg"
    } on error {msg} {
        puts "other: $msg"
    } finally {
        puts "checked $v"
    }
}
catch {check -1} msg opts
puts [dict get $opts -errorcode]
```

```
ok: 5
checked 5
range: negative: -5
checked -5
other: not a number: abc
checked abc
APP RANGE
```

После ошибки в `::errorInfo` лежит цепочка вызовов, а в `::errorCode` —
код:

```tcl
proc mean {values} {
    set sum 0
    foreach v $values {incr sum $v}
    expr {$sum / [llength $values]}
}
catch {mean {}} msg
puts $::errorInfo
puts $::errorCode
```

```
divide by zero
    while executing
"expr {$sum / [llength $values]}"
    (procedure "mean" line 4)
    invoked from within
"mean {}"
ARITH DIVZERO {divide by zero}
```

- `return -code error "текст"` завершает процедуру с ошибкой, как
  `error`.
- В словаре, который `catch` кладёт в третью переменную, есть `-code`,
  `-level`, `-errorinfo`, `-errorcode` и `-errorline`, как в Tcl 8.6;
  `-errorstack` в DGX нет.
- Ошибка, которую никто не перехватил, завершает скрипт, в котором
  случилась. В прошивке программа получает сообщение, файл, строку и
  цепочку вызовов, а остальные скрипты продолжают работать.
- `out of memory` случается, когда кончается память, которую программа
  выделила скриптам; `catch` её перехватывает, и интерпретатор остаётся
  рабочим. `too many nested evaluations (infinite loop?)` — стек скрипта
  заполнен, обычно слишком глубокой рекурсией.

Часть ошибок DGX находит при компиляции. Этот файл ничего не печатает:

```tcl
puts "start"
gpio_set 4 1
```

```
lesson.tcl:2: invalid command name "gpio_set"
```

`tclsh` напечатает `start` и упадёт на второй строке. Для платы такая
ошибка останавливает сборку прошивки с указанием файла и строки — до того,
как что-либо будет прошито.

**Попробуйте:** перехватить `expr {1 / 0}` через `try` и
`trap {ARITH DIVZERO}`.

## 15. Время и паузы

Здесь DGX отличается от `tclsh` самим устройством программы. В `tclsh`
`after 500` останавливает всю программу на полсекунды. В DGX он ставит на
паузу только тот скрипт, который его вызвал, а остальные скрипты и задача
программы продолжают работать.

```tcl
puts "before"
after 500
puts "half a second later"
after 200 {puts "a script run 200 ms later"}
set id [after 300 {puts "never printed"}]
after cancel $id
puts "the main script ends"
```

```
before
half a second later
the main script ends
a script run 200 ms later
```

- `after мс скрипт` выполняет скрипт один раз через `мс` миллисекунд,
  отдельным скриптом на глобальном уровне. Он возвращает идентификатор,
  `after#0`, и `after cancel` с этим идентификатором скрипт отменяет.
- В `tclsh` такие скрипты выполняются только из цикла событий, `vwait`,
  поэтому он завершает этот файл, не выполнив их, и печатает только первые
  три строки. Цикла событий, в который надо войти, в DGX нет: `dgx_tclsh`
  выполняет файл, пока есть готовый скрипт или скрипт, ждущий времени, а
  прошивка выполняет скрипты, пока программа вызывает интерпретатор.

Два скрипта с паузами работают по очереди:

```tcl
proc ticker {name ms times} {
    for {set i 1} {$i <= $times} {incr i} {
        after $ms
        puts "$name $i"
    }
}
after 0 {ticker fast 100 5}
after 0 {ticker slow 230 2}
puts "both started"
```

```
both started
fast 1
fast 2
slow 1
fast 3
fast 4
slow 2
fast 5
```

`uptime`, команда DGX, даёт время от запуска: структуру из целых секунд
`sec` и микросекунд `us`. `uptime since $t` даёт миллисекунды, прошедшие с
`$t`, `uptime diff ms $b $a` — между двумя отметками,
`uptime add $t 250ms` — отметку позже `$t`, а `uptime min` и `uptime max` —
самую раннюю и самую позднюю из нескольких. Это время для измерения
промежутков, а не время суток. Команды `clock` в DGX нет: время суток, от
SNTP или от часов реального времени, даёт команда, которую добавляет
программа.

```tcl
set start [uptime]
after 250
puts "[uptime since $start] ms"
set t [uptime]
puts [dict keys $t]
```

```
250 ms
sec us
```

`after next мс` — собственная пауза DGX: она отсчитывается от предыдущего
срока скрипта, а не от текущего момента, поэтому цикл держит ровный шаг,
сколько бы ни занимала его работа. Десять повторов по 100 мс, в каждом
несколько миллисекунд работы:

```tcl
# несколько миллисекунд работы на компьютере
proc work {} {
    for {set k 0} {$k < 2000000} {incr k} {}
}
proc turns {how} {
    set start [uptime]
    for {set i 0} {$i < 10} {incr i} {
        if {$how eq "next"} {after next 100} else {after 100}
        work
    }
    puts "$how: 10 turns in [uptime since $start] ms"
}
turns next
turns plain
```

```
next: 10 turns in 1009 ms
plain: 10 turns in 1086 ms
```

С `after next` десять повторов занимают 1000 мс плюс работу последнего, с
`after` каждый повтор добавляет свою работу. Числа меняются от запуска к
запуску и зависят от скорости компьютера.

`after idle` и `after info` нет, как нет `vwait` и сопрограмм: скрипт,
которому надо подождать, встаёт на паузу там, где он есть.

**События.** На плате команда на C может поставить скрипт на паузу до
события или выполнять команду при каждом его приходе. Набор `gpio` из DGX
делает и то и другое для выводов:

```tcl
gpio mode 0 pullup
proc pressed {level} {
    after 20
    if {[gpio get 0]} return  ;# снова высокий уровень: дребезг при отпускании или помеха
    puts "pressed"
}
gpio on 0 falling pressed
```

`gpio on 0 falling pressed` при каждом спаде на GPIO 0 выполняет `pressed`
отдельным скриптом и добавляет уровень последним аргументом.
`gpio wait 0 falling -timeout 5000` ставит вызвавший его скрипт на паузу до
спада, но не больше чем на 5 с. Обработчик может делать паузы, как любой
скрипт: здесь он ждёт 20 мс, пока успокоятся контакты кнопки. Пока он
работает, его событие не запускает его повторно; спады, пришедшие за это
время, сливаются в один, который запустит обработчик ещё раз, когда тот
закончится.

**Попробуйте:** два «светодиода», напечатанных текстом: один мигает каждые
300 мс, другой каждые 500 мс, каждый в своём цикле, запущенном через
`after 0`.

## 16. Классы и объекты

В DGX есть классы и объекты TclOO, объектной системы, встроенной в
Tcl 8.6, — без некоторых её частей. Класс определяется через
`oo::class create`; `new` создаёт объект и даёт ему имя, `create` — с
заданным именем. Объект — это команда, а его методы — её подкоманды:

```tcl
oo::class create counter {
    variable n
    constructor {{start 0}} {
        set n $start
    }
    method inc {{by 1}} {
        incr n $by
    }
    method value {} {
        return $n
    }
    destructor {
        puts "counter at $n destroyed"
    }
}

set c [counter new]
$c inc
$c inc 5
puts [$c value]
counter create total 100
total inc
puts [total value]
$c destroy
puts [catch {$c value} msg]
puts $msg
```

```
6
101
counter at 6 destroyed
1
invalid command name "counter#1"
```

- `variable` объявляет переменные каждого объекта, которые видят все
  методы класса.
- Конструктор получает аргументы `new` или `create`; `destroy` выполняет
  деструктор, и объекта больше нет.
- `new` называет объект по классу, `#` и номеру: `counter#1`, тогда как
  `tclsh` даёт имя вроде `::oo::Obj12`. `create` принимает имя из букв,
  цифр и `_`.
- Объект живёт, пока его не уничтожат: переменная, в которой лежит его
  имя, объект не удерживает.

Метод, имя которого начинается со строчной буквы, можно вызвать снаружи;
остальные вызываются только из методов самого объекта, через `my`.
`superclass` делает класс производным от другого: он получает методы
базового и может переопределить часть из них; `next` вызывает одноимённый
метод базового класса:

```tcl
oo::class create sensor {
    variable name readings
    constructor {n} {
        set name $n
        set readings {}
    }
    method add {v} {
        lappend readings $v
        my Check $v
        return [llength $readings]
    }
    method Check {v} {
        if {$v > 50} {puts "$name: $v is too high"}
    }
    method mean {} {
        set sum 0.0
        foreach v $readings {set sum [expr {$sum + $v}]}
        expr {$sum / [llength $readings]}
    }
    method describe {} {
        return "$name, [llength $readings] readings"
    }
}

oo::class create thermometer {
    superclass sensor
    variable unit
    constructor {n u} {
        next $n
        set unit $u
    }
    method describe {} {
        return "[next] in $unit"
    }
}

set t [thermometer new kitchen C]
$t add 21
$t add 23
$t add 55
puts [$t describe]
puts [$t mean]
puts [catch {$t Check 1} msg]
puts $msg
```

```
kitchen: 55 is too high
kitchen, 3 readings in C
33.0
1
unknown method "Check": must be add, describe, destroy or mean
```

`self` даёт имя объекта — например, для скрипта, который обратится к
объекту позже:

```tcl
oo::class create timer {
    variable name
    constructor {n} {set name $n}
    method start {ms} {
        after $ms [list [self] fire]
        return "[self] fires in $ms ms"
    }
    method fire {} {
        puts "$name fired"
        my destroy
    }
}
set t [timer new kettle]
puts $t
puts [$t start 100]
```

```
timer#1
timer#1 fires in 100 ms
kettle fired
```

В `tclsh` объект получит имя вроде `::oo::Obj12`, а скрипт `after`
выполнится только из `vwait`, как сказано в уроке 15.

Классы создаются при компиляции файла, поэтому класс определяется в файле,
на его верхнем уровне, и примеры этого урока запускаются как файлы.
Компилятор знает все классы файла: вызов метода, которого у класса нет,
записанный как есть, останавливает сборку:

```tcl
oo::class create counter {
    variable n
    constructor {} {set n 0}
    method inc {} {incr n}
}
counter create total
total bogus
```

```
lesson.tcl:7: unknown method "bogus": must be destroy or inc
```

`tclsh` выдаст то же сообщение, когда дойдёт до этой строки. Чего из TclOO
в DGX нет: `oo::objdefine`, `mixin`, `filter`, `forward`, второго базового
класса и классов, которые создаются или меняются во время работы скриптов.

**Попробуйте:** класс `stack` с методами `push`, `pop` и `size`, который
хранит элементы в списке.

## 17. Чем DGX отличается от tclsh

Коротко; подробности — в [полном руководстве](tcl-reference-ru.md):

- Скрипты компилируются до выполнения, и многие ошибки находятся уже
  тогда: неизвестная команда, неверное число слов у команды на C,
  выражение с подстановкой без фигурных скобок, имя с `::`.
- Целые числа 32-битные, а где скрипт просит об этом через `int64_t`,
  64-битные, и переполнение — ошибка; числа с плавающей точкой
  — 32-битный `float`; ноль в начале не делает число восьмеричным.
- `<`, `>`, `<=` и `>=` сравнивают только числа; `lt`, `gt`, `le` и `ge`
  сравнивают строки, как в Tcl 9; `<<<` и `>>>` сдвигают 32 бита без
  знака.
- Встроенные команды переопределить нельзя, а `rename` переименовывает
  только процедуры.
- Нет пространств имён, массивов, регулярных выражений, `clock`, файлов,
  сокетов, `exec`, `subst`, `apply`, сопрограмм, `vwait`, `package` и
  `source`.
- `after мс` ставит на паузу только вызвавший его скрипт; `after next`
  держит ровный шаг; скрипты `after` выполняются без цикла событий.
- `struct`, `const` и `enum` — команды DGX, а `$(выражение)` — значение
  выражения.
- Символ за пределами U+FFFF — один символ; `format %x` отрицательного
  числа пишет 32 бита.
- Классы — подмножество TclOO и создаются при компиляции файла; `new`
  называет объекты `counter#1`.
- Имя, которое начинается с `&`, — ссылка на объект программы, а имя,
  которое начинается с точки, — путь экземпляра, как Tk называет виджеты;
  ни тем ни другим нельзя назвать процедуру. И то и другое — значения,
  которые программа даёт скриптам; они описаны в [C API](tcl-c-api-ru.md).
