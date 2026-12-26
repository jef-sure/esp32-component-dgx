# The lamp blinks five times, and a bulb at a path is made and dimmed. Of the
# commands the firmware keeps, the script calls puts of the core, two of the
# extension lamp, the command bulb and the subcommand configure of its class,
# not level, and one of the set shade; for, set, incr, expr and after are instructions of the module.
# SWITCHES and PAUSE_MS are constants of house.tcmd.
for {set i 0} {$i < $SWITCHES} {incr i} {
    lamp set [expr {$i % 2}]
    after $PAUSE_MS
}
bulb .hall -level 80
.hall configure -level 20
shade set BRIGHT
puts "blinked [lamp count] times"
