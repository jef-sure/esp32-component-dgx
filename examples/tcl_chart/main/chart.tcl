# The script of tcl_chart, on a CYD (ESP32-2432S028R). It draws on the display
# the program lends it as &screen, in the font it lends as &font: a chart of
# the last 60 values of a temperature, a curve, and of a humidity, bars on the
# right scale, a value of each every second, and a ring that shows the humidity
# now. The values are made up here; a program with a sensor gives them as
# commands of its own.

set paper 0x0a1430
set ink   0xa0a8c0
dgx fill &screen $paper
dgx text draw &screen 8 16 "Temperature and humidity" -color 0xffc828 -paper $paper

# the field leaves room for the axes: 36 pixels on the left and on the right,
# the labels of the bottom one under it
set c [dgx chart new 40 28 240 180 60 -paper $paper -grid 0x303848 -gridx 10]
# the humidity in %, translucent bars on the right scale, and over them the
# temperature in tenths of a degree, a soft curve: the series are drawn in
# their order, each over the ones before, and mixed with the paper, as the
# display cannot be read
dgx chart series $c bars 0x4080ff -right -opacity 140 -paper $paper
dgx chart series $c curve 0xff8040 -width 2 -soft -paper $paper
# the axes: the chart draws them again itself when its scales change, and the
# bottom one as its marks move with the values; -paper clears the old labels
dgx chart axis &screen $c left -color $ink -decimals 1 -unit ° -paper $paper
dgx chart axis &screen $c right -color $ink -unit % -paper $paper
dgx chart axis &screen $c bottom -color $ink -every 10 -paper $paper

# a value of each every second; every 60 values the log tells how long they took
set i 0
set mark [uptime]
while {1} {
    after next 1000
    set t [expr {round(215 + 40 * sin($i / 9.0) + 12 * sin($i / 2.3))}]
    set h [expr {round(55 + 20 * cos($i / 13.0))}]
    dgx chart push &screen $c $h $t
    dgx chart pie &screen 300 12 5 9 [list $h [expr {100 - $h}]] {0x4080ff 0x303848} -soft -paper $paper
    if {[incr i] % 60 == 0} {
        puts "tcl_chart: 60 values in [uptime since $mark] ms"
        set mark [uptime]
    }
}
