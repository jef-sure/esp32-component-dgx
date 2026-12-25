# The script of romfs_demo, on a CYD (ESP32-2432S028R). It lies in the pack of the partition res, as tcl/demo.dgxt,
# and draws with what else the pack holds: an icon, a font and a text. The program lends it the pack as &res and the
# display as &screen.

set paper  0x0a1430
set ink    0xe8ecf8
set grey   0x8890a8
set yellow 0xffc828
set edge   0x2850a0

lassign [dgx size &screen] width height
dgx fill &screen $paper
dgx rect &screen 0 0 $width $height $edge

set font [romfs font &res fonts/body.dgxf]
set icon [romfs picture &res pictures/icon.dgxi]

# a line of text: the letters have soft edges, mixed with the paper -bg names, as a display behind a bus cannot be
# read back
proc say {x y text color} {
    global font paper
    dgx text draw &screen $x $y $text -font $font -color $color -bg $paper
}

dgx image draw &screen 12 10 $icon -color $yellow -paper $paper
say 54 31 "All of this comes from a romfs pack" $yellow
dgx line &screen 12 50 307 50 $edge

# the first line of a text of the pack; the whole of it goes to the console
set help [romfs read &res texts/help.txt]
say 12 72 "texts/help.txt:" $grey
say 12 92 [string trimright [lindex [split $help \n] 0]] $ink
puts [string trimright $help]
dgx line &screen 12 106 307 106 $edge

# every file of the pack, the directories walked into
proc files {directory} {
    set found {}
    foreach name [romfs list &res $directory] {
        if {[string match */ $name]} {
            lappend found {*}[files $directory$name]
        } else {
            lappend found $directory$name
        }
    }
    return $found
}
puts "the pack holds: [romfs list &res]"
set found [files ""]

# a name too wide for its column is cut, so that it does not run into the sizes
proc fitted {name} {
    global font
    set shown $name
    while {[lindex [dgx text size $shown -font $font] 0] > 204} {
        set name [string range $name 0 end-1]
        set shown $name...
    }
    return $shown
}

# the files and their sizes: five rows fit, so of more than five the last row tells how many are left out
say 12 128 "Files of the pack, in bytes:" $grey
set y 148
set left [llength $found]
foreach name $found {
    set size [romfs size &res $name]
    puts "  $name, $size bytes"
    if {$y == 220 && $left > 1} {
        say 24 $y "and $left more" $grey
        set y 240
    } elseif {$y < 240} {
        say 24 $y [fitted $name] $ink
        dgx text draw &screen 236 $y $size -font $font -color $ink -bg $paper -field 60 -align right
        incr y 18
    }
    incr left -1
}
