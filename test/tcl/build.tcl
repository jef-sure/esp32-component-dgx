# What a firmware compiles with it: three commands of the set, one more that
# a callback names, puts of the core, and a class whose objects hold no
# variables, so that the firmware keeps the classes and not the fields of an
# owner.
light set 1
puts "on: [light get]"
light every 100 {light blink}
oo::class create lamp {method on {} {light set 1}}
