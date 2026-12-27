# vector_ways.tcl
#
#  An element of a vector read and written in every way the executor has for it, each beside the same by a list:
#  test_tcl_vector.c runs these lines as the body of a procedure and as a script of their own, where the variables are
#  global. A list after a command makes its own value one nobody uses, as the short ways need. bad counts what differs,
#  runs the indices tried.
#  Copyright (c) 2026 Anton Petrusevich
#      Author: Anton Petrusevich
#
foreach type {int8 uint8 int16 int32 float rgb565 rgb888} {
    set v [vector new $type {4 3}]
    set w [vector new $type {4 3}]
    vector set $v 0 {1 2 3 4 200 201 202 100 0 9 10 11}
    vector copy $v $w
    for {set y -1} {$y < 4} {incr y} {
        for {set x -1} {$x < 5} {incr x} {
            # the element by two integers, moved by constants: where it is, or -1
            set n [expr {$x >= 0 && $x < 4 && $y >= 0 && $y < 3 ? $y * 4 + $x : -1}]
            set m [expr {$x >= 1 && $x < 5 && $y >= -1 && $y < 2 ? ($y + 1) * 4 + $x - 1 : -1}]
            set c [catch {set a $v($x,$y); list}]
            same "$type $x,$y" [expr {$c ? "none" : $a}] [expr {$n < 0 ? "none" : [at $v $n]}]
            set c [catch {set a [list $v($x-1,$y+1)]}]
            same "$type $x-1,$y+1" [expr {$c ? "none" : $a}] [expr {$m < 0 ? "none" : [at $v $m]}]
            set a [expr {$v($x-1,$y+1) ?? 0}]
            same "$type $x-1,$y+1 ?? 0" $a [expr {$m < 0 ? 0 : [at $v $m]}]
            set a [expr {$v($x,$y) ?? -5}]
            same "$type $x,$y ?? -5" $a [expr {$n < 0 ? -5 : [at $v $n]}]
            foreach s {10 0.5} {
                set a [expr {$s + ($v($x,$y) ?? 0)}]
                same "$type $s + $x,$y" $a [expr {$s + ($n < 0 ? 0 : [at $v $n])}]
            }
            foreach k {7 -300 1.5 0x1000000 text} {
                set c [catch {set v($x,$y) $k; list}]
                set d [expr {$n < 0 ? 1 : [catch {vector set $w $n [list $k]}]}]
                same "$type set $x,$y $k" "$c [vector get $v]" "$d [vector get $w]"
            }
            set c [catch {set v($x-1,$y+1) 6; list}]
            if {$m >= 0} { vector set $w $m {6} }
            same "$type set $x-1,$y+1" "$c [vector get $v]" "[expr {$m < 0}] [vector get $w]"
            # incr takes integers alone, as that of a variable
            set k 100
            set c [catch {incr v($x,$y) $k; list}]
            if {!$c} { vector set $w $n [list [expr {[at $w $n] + 100}]] }
            same "$type incr $x,$y" "$c [vector get $v]" "[expr {$n < 0 || $type eq "float"}] [vector get $w]"
            set c [catch {set v($x,$y) 9; list}]
            if {$n >= 0} { vector set $w $n {9} }
            same "$type set $x,$y 9" "$c [vector get $v]" "[expr {$n < 0}] [vector get $w]"
            # the value of set and of incr is the number the vector kept
            foreach k {7 -300 1.5 0x1000000 text} {
                set c [catch {set a [set v($x,$y) $k]}]
                set d [expr {$n < 0 ? 1 : [catch {vector set $w $n [list $k]}]}]
                same "$type value of set $x,$y $k" "$c [expr {$c ? "none" : $a}] [vector get $v]" "$d [expr {$d ? "none" : [at $w $n]}] [vector get $w]"
            }
            set k 100
            set c [catch {set a [incr v($x,$y) $k]}]
            if {!$c} { vector set $w $n [list [expr {[at $w $n] + 100}]] }
            same "$type value of incr $x,$y" "$c [expr {$c ? "none" : $a}] [vector get $v]" "[expr {$n < 0 || $type eq "float"}] [expr {$c ? "none" : [at $w $n]}] [vector get $w]"
            incr runs
        }
    }
    for {set i -2} {$i < 15} {incr i} {
        set in [expr {$i >= 0 && $i < 12}]
        set c [catch {set a $v($i); list}]
        same "$type $i" [expr {$c ? "none" : $a}] [expr {$in ? [at $v $i] : "none"}]
        set a [expr {$v($i+1) ?? 0}]
        same "$type $i+1 ?? 0" $a [expr {$i >= -1 && $i < 11 ? [at $v [expr {$i + 1}]] : 0}]
        set a [expr {1 + ($v($i) ?? 0)}]
        same "$type 1 + $i" $a [expr {1 + ($in ? [at $v $i] : 0)}]
        set k 2
        set c [catch {set a [expr {$k + $v($i)}]; list}]
        same "$type 2 + $i" [expr {$c ? "none" : $a}] [expr {$in ? 2 + [at $v $i] : "none"}]
        set c [catch {set a [vector get $v $i]}]
        same "$type get $i" [expr {$c ? "none" : $a}] [expr {$in ? [at $v $i] : "none"}]
        set c [catch {set v($i) 5; list}]
        if {$in} { vector set $w $i {5} }
        same "$type set $i 5" "$c [vector get $v]" "[expr {!$in}] [vector get $w]"
        set c [catch {incr v($i) 3; list}]
        if {$in && $type ne "float"} { vector set $w $i [list [expr {[at $w $i] + 3}]] }
        same "$type incr $i 3" "$c [vector get $v]" "[expr {!$in || $type eq "float"}] [vector get $w]"
        set c [catch {vector set $v $i 90; list}]
        if {$in} { vector set $w $i {90} }
        same "$type vector set $i 90" "$c [vector get $v]" "[expr {!$in}] [vector get $w]"
        foreach k {7 -300 1.5 0x1000000 text} {
            set d [expr {$in ? [catch {vector set $w $i [list $k]}] : 1}]
            set c [catch {set v($i) $k; list}]
            same "$type set $i $k" "$c [vector get $v]" "$d [vector get $w]"
            set c [catch {vector set $v $i $k; list}]
            same "$type vector set $i $k" "$c [vector get $v]" "$d [vector get $w]"
        }
        incr runs
    }
    set a $v(3)
    same "$type 3" $a [at $v 3]
    set v(3) 8
    set k [catch {incr v(3) 8}]
    same "$type v(3) = 8 + 8" "$k [at $v 3]" [expr {$type eq "float" ? "1 8.0" : "0 16"}]
    # a part with gaps between its rows
    set p [vector part $v {1 0} {2 2}]
    foreach i {0 1 2 3} n {1 2 5 6} {
        set a $p($i)
        same "$type part $i" $a [at $v $n]
        set a [vector get $p $i]
        same "$type part get $i" $a [at $v $n]
        set p($i) 64
        same "$type part set $i" [at $v $n] [at $p $i]
        set x [expr {$i % 2}]
        set y [expr {$i / 2}]
        set a $p($x,$y)
        same "$type part $x,$y" $a [at $v $n]
    }
}
# no vector: one index is that of a list, two are the name of a field as it was written
set i 5
set y 2
set f 7
set c [catch {set a $f($i-1)} a]
same "field -" $a {can't read "f(4)": list index out of range}
set c [catch {set a $f($i+1, $y-7)} a]
same "field + and -" $a {can't read "f(5+1, 2-7)": variable isn't array}
set c [catch {set a [expr {$f($i,$y+3) ?? 0}]} a]
same "field ??" $a {can't read "f(5,2+3)": variable isn't array}
set c [catch {set f($i-1) 8; list} a]
same "field written" $a {can't set "f(4)": list index out of range}
set c [catch {set a $f(4)} a]
same "field 4" $a {can't read "f(4)": list index out of range}
# a vector in a list, and in a list in it
set v [vector new int16 4]
vector set $v 0 {5 6 7 8}
set l [list 0 $v [list $v]]
set i 1
set x 3
same "path read" "$l(1.0) $l($i.$x) $l(2.0.$i) $l($i.$x-1)" "5 8 6 7"
set a [set l($i.$x) 70000]
same "path set" "$a [at $v 3]" "4464 4464"
set l($i.0) 1
incr l($i.0)
incr l(2.0.1) 3
same "path written" [vector get $v] "2 9 7 4464"
same "path ??" "[expr {$l($i.4) ?? 9}] [expr {$l($i.$x+1) ?? 0}] [expr {$l($i.$x) ?? 0}]" "9 0 4464"
set c [catch {set l($i.4) 1} a]
same "path outside" "$c $a" {1 can't set "l(1.4)": outside the vector of 4}
vector destroy $v
set c [catch {set a $l($i.0)} a]
same "path dead" $c 1
