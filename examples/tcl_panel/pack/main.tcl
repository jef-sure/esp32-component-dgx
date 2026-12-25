# The script of tcl_panel, on a CYD (ESP32-2432S028R). It and all it shows lie in the pack of the partition res, which is
# replaced without the program: by cable, or from an SD card. The program lends it the display as &screen and the pack
# as &res, and has every command of Tcl and of DGX, whether this script calls it or not.

set paper  0x0a1430
set ink    0xe8ecf8
set yellow 0xffc828

lassign [dgx size &screen] width height
dgx fill &screen $paper

set font [romfs font &res fonts/body.dgxf]
set icon [romfs picture &res pictures/icon.dgxi]

# a line of text in the middle of the display. The letters have soft edges, mixed with the paper -bg names, as a display
# behind a bus cannot be read back
proc say {y text color} {
    global font paper width
    dgx text draw &screen 0 $y $text -font $font -color $color -bg $paper -field $width -align center
}

lassign [dgx image size $icon] icon_width icon_height
dgx image draw &screen [expr {($width - $icon_width) / 2}] 30 $icon -color $yellow -paper $paper

# the first line of a text of the pack, in lines as wide as the display
set y 112
set line ""
foreach word [split [lindex [split [romfs read &res texts/hello.txt] \n] 0]] {
    if {[lindex [dgx text size "$line $word" -font $font] 0] > $width - 20} {
        say $y $line $ink
        incr y 24
        set line ""
    }
    set line [string trim "$line $word"]
}
say $y $line $ink

# the seconds since the start: a display that counts is one whose script runs
for {set seconds 0} {1} {incr seconds} {
    say 212 "$seconds s" $yellow
    after next 1000
}
