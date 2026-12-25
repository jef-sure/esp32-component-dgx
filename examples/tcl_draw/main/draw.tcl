# The script of tcl_draw, on a CYD (ESP32-2432S028R). It draws on the display
# the program lends it as &screen, writes with the fonts it lends as &title
# and &font, draws the icon it lends as &icon, and shows the free heap the
# program gives it in the variable heap_kb. Then a ball flies in a box at the bottom of the screen, 25 frames a
# second, each frame drawn in a piece of memory and sent to the display whole,
# and a gauge in the top right corner shows how far across the box it is.

set start [uptime]
lassign [dgx size &screen] width height
set paper 0x0a1430
set ink   0xa0a8c0
set edge  0x2850a0

# the background, and a frame around the screen
dgx fill &screen $paper
dgx rect &screen 0 0 $width $height $edge

# the title, and the free heap in the font the program lends as &font. The
# letters have soft edges, and -bg gives them their paper: a display behind a
# bus cannot be read, so they would be hard without it
dgx text draw &screen 10 30 "Tcl draws on DGX" -font &title -color 0xffc828 -bg $paper
dgx text draw &screen 10 52 "$heap_kb kb of heap free" -color $ink -bg $paper
# an icon made at build time from a PNG, the program lends it as &icon: a mask
# of how much of each pixel it covers, drawn in yellow, its soft edges mixed
# with the paper
dgx image draw &screen 200 32 &icon -color 0xffc828 -paper $paper

# a rectangle, filled, in a frame
dgx rect &screen 14 70 56 40 0xe04848 -fill
dgx rect &screen 10 66 64 48 0xffffff
# a circle, filled, in a ring
dgx circle &screen 122 90 20 0x48c060 -fill
dgx circle &screen 122 90 24 0xffffff
# a fan of nine lines, from red to blue
for {set i 0} {$i <= 8} {incr i} {
    set a [expr {3.14159265 * $i / 8}]
    set x [expr {196 + round(42 * cos($a))}]
    set y [expr {112 - round(42 * sin($a))}]
    dgx line &screen 196 112 $x $y [expr {(255 - $i * 31) << 16 | $i * 31}]
}
# a square of pixels, one by one: red grows to the right, green down
for {set y 0} {$y < 40} {incr y} {
    for {set x 0} {$x < 40} {incr x} {
        dgx pixel set &screen [expr {256 + $x}] [expr {70 + $y}] [expr {$x * 6 << 16 | $y * 6 << 8 | 0x60}]
    }
}
# what each one is
foreach {x word} {28 rect 104 circle 182 line 260 pixel} {
    dgx text draw &screen $x 132 $word -color $ink -bg $paper
}
puts "tcl_draw: the picture drawn in [uptime since $start] ms"

# a gauge of 270 degrees in a piece of memory of its own, sent to the display
# whole: there the soft edges of the ring and of the needle are mixed with
# what lies under them, which the display behind its bus cannot do. The
# needle stands where the value is, by less than a pixel at a time
set gside 56
set gauge [dgx vscreen new $gside $gside]
proc gauge {value} {
    global gauge gside paper
    set c [expr {$gside / 2}]
    set to [expr {225 - 2.7 * $value}]
    set a [expr {$to * 3.14159265 / 180}]
    dgx fill $gauge $paper
    dgx ring $gauge $c $c 21 25 0x303848 -from 225 -to -45 -round -soft
    dgx ring $gauge $c $c 21 25 0x40c0ff -from 225 -to $to -round -soft
    dgx wedge $gauge $c $c [expr {$c + 18 * cos($a)}] [expr {$c - 18 * sin($a)}] 5 1.5 0xff4040 -round -soft
    dgx vscreen copy $gauge &screen 256 8
}

# the box the ball flies in, and the places of its centre inside the frame
set left0  9
set top0   141
set right0 310
set bottom0 230
dgx rect &screen [expr {$left0 - 1}] [expr {$top0 - 1}] [expr {$right0 - $left0 + 3}] [expr {$bottom0 - $top0 + 3}] $edge
set r 10
set dx 3
set dy 2
# a piece of memory as large as the ball with the way it goes in one frame on
# each side: it covers the old place of the ball and the new one, and the
# display gets both at once, so the ball does not blink
set side [expr {2 * $r + 2 * 3 + 2}]
set piece [dgx vscreen new $side $side]
set x [expr {$left0 + $r + 20}]
set y [expr {$top0 + $r + 10}]
gauge [expr {100.0 * ($x - $left0) / ($right0 - $left0)}]
# every 250 frames the log tells how long they took: 10000 ms when the script keeps its pace
set frames 0
set mark [uptime]
while {1} {
    after next 40
    set ox $x
    set oy $y
    incr x $dx
    incr y $dy
    # a bounce off a side of the box
    if {$x < $left0 + $r || $x > $right0 - $r} {
        set dx [expr {-$dx}]
        incr x [expr {2 * $dx}]
    }
    if {$y < $top0 + $r || $y > $bottom0 - $r} {
        set dy [expr {-$dy}]
        incr y [expr {2 * $dy}]
    }
    # the corner of the piece on the screen, kept inside the frame of the box
    set left [expr {min(max(min($x, $ox) - $r - 1, $left0), $right0 + 1 - $side)}]
    set top  [expr {min(max(min($y, $oy) - $r - 1, $top0), $bottom0 + 1 - $side)}]
    dgx fill $piece $paper
    dgx circle $piece [expr {$x - $left}] [expr {$y - $top}] $r 0xff7828 -fill
    dgx vscreen copy $piece &screen $left $top
    # the gauge five times a second
    if {$frames % 5 == 0} {
        gauge [expr {100.0 * ($x - $left0) / ($right0 - $left0)}]
    }
    if {[incr frames] == 250} {
        puts "tcl_draw: 250 frames in [uptime since $mark] ms"
        set frames 0
        set mark [uptime]
    }
}
