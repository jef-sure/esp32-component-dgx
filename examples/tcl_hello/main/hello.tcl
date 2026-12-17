# The script of tcl_hello, on a CYD (ESP32-2432S028R). The LED of the board
# blinks; each press of the BOOT button takes the next color, which blinks
# at a pace of its own; the serial port tells of each press, and every ten
# seconds how long the board has been up.

# the LED of the board, red, green and blue: each lights while its pin is low
set leds   {4 16 17}
set names  {red green blue}
# the LED turns over every 4, 2 or 1 ticks of 125 ms by its color: 1, 2 and
# 4 blinks a second
set every  {4 2 1}
set color 0
set lit    0
set blinks 0
set presses 0

foreach pin $leds {
    # high first, so that the LED stays dark when its pin becomes an output
    gpio set $pin 1
    gpio mode $pin output
}
# the BOOT button pulls GPIO 0 low while it is held
gpio mode 0 pullup

# at each falling edge of the button: a new script, with the level as its word
proc pressed {level} {
    global leds names every color lit presses
    # the contacts bounce for a few milliseconds: a press is a pin still low
    # 20 ms after it fell
    after 20
    if {[gpio get 0]} return
    set down [uptime]
    gpio set [lindex $leds $color] 1
    set lit 0
    set color [expr {($color + 1) % [llength $leds]}]
    incr presses
    puts "press $presses: [lindex $names $color], [expr {4 / [lindex $every $color]}] blinks a second"
    # held until it is let go, at most 10 seconds
    if {[gpio wait 0 rising -timeout 10000] eq ""} {
        puts "held for more than 10 s"
    } else {
        puts "held for [uptime since $down] ms"
    }
}
gpio on 0 falling pressed

# every ten seconds, as a script of its own
proc report {} {
    global names color blinks presses
    set t [uptime]
    puts "up $t(sec) s: [lindex $names $color], blinks $blinks, presses $presses"
    after 10000 report
}
after 10000 report

puts "hello from Tcl: the LED blinks [lindex $names $color], and BOOT takes the next color"
# a tick of 125 ms, kept even by after next however long the rest takes
set ticks 0
while {1} {
    after next 125
    if {[incr ticks] % [lindex $every $color]} continue
    set lit [expr {!$lit}]
    gpio set [lindex $leds $color] [expr {!$lit}]
    incr blinks $lit
}
