# A thermostat: it keeps the room at the temperature the settings of the
# program name, switching the heater on and off, and a knob moves that
# temperature. room, knob, settings and &room come from the program,
# thermostat.c; thermostat.tcmd describes them.

# the time since the start, in seconds
proc now {} {
    set t [uptime]
    format "%2d.%03d" $t(sec) [expr {$t(us) / 1000}]
}

# each turn of the knob runs this, with its clicks as the last word
proc turned {clicks} {
    global settings
    incr settings(target) $clicks
    puts "[now] knob $clicks: keep $settings(target) degrees"
}
knob on turned

puts "[now] $settings(name): keep $settings(target) degrees"
after 6000 {puts "[now] six seconds since the start"}

# twice a second for ten seconds, on the half second: the heater goes on
# below the target less half a degree, and off above it plus half a degree
set start [uptime]
set heating 0
for {set i 0} {$i < 20} {incr i} {
    set t [room temperature &room]
    set on [expr {$t < $settings(target) - 0.5 || ($heating && $t < $settings(target) + 0.5)}]
    if {$on != $heating} {
        set heating $on
        room heat &room $on
        puts "[now] [format %.1f $t] degrees: heater [expr {$on ? "on" : "off"}]"
    }
    after next 500
}
puts "[now] done in [uptime since $start] ms"

# a value that does not fit the field is an error, which catch intercepts
if {[catch {set settings(target) 200} message]} {
    puts "[now] $message"
}

# an error that nothing intercepts ends the script, and the program is told
room heat &cellar on
