#!/usr/bin/env python3
"""The two ways to what a path leads to, beside each other: path_ways.py DGX_TCLSH FIRST COUNT

A path written in the script, $c($i.flap.end), is an instruction with its steps on the stack; the same name made when the
script runs, [set $n], is read as a text. Each number from FIRST on makes a script of random operations on a list of
structures and lists, done both ways in two procedures, which must give the same result, the same error and the same value
of the variable and of a copy taken before.
"""
import random
import re
import subprocess
import sys
import tempfile

HEAD = """struct flap {start {rush 0}}
struct card {{x 0} {text ab} {flaps 0} {flap {}} {images {}} {5 five}}
struct odd {{.w.ok 1} {a.b 2} {a {3 4}} {v {5 6 7 8}}}
proc start {} {
    return [list [card 1 a 2 [list [flap 5 1] [flap 6]] {p q}] {1 {2 3} {4 {5 6}}} [odd] [card 9 zz 3] {a b} [dict create k 1 z 2] x 7 \\
                [list [list 1 2.5] end]]
}
"""
STEPS = ["0", "1", "2", "3", "4", "5", "8", "9", "-1", "end", "end-1", "end+1", "x", "text", "flaps", "flap", "images", "start", "rush", "v",
         "a", "k", "nope", "01", "", ".w.ok", "a.b", "0.flap.1", "1.2.1"]
VALUES = ["5", "ab", "2.5", "{1 2}", "[card 3]", "$c", "[list 1 [list 2 3]]"]
LINKS = ["0", "2", "1", "end", "0.flap", "2.v"]
# an operation on NAME: written in the script, and with the name in n
WAYS = {
    "load": ("set r $NAME", "set r [set $n]"),
    "store": ("set r [set NAME VALUE]", "set r [set $n VALUE]"),
    "store.void": ("set NAME VALUE", "set $n VALUE"),
    "incr": ("set r [incr NAME 3]", "set r [incr $n 3]"),
    "incr.void": ("incr NAME", "incr $n"),
    "list": ("foreach q $NAME {append r <$q>}", "foreach q [set $n] {append r <$q>}"),
    "lappend": ("set r [lappend NAME w]", "set r [lappend $n w]"),
    "else": ('set r [expr {$NAME ?? "none"}]', "set r [other $n none]"),
    "zero": ("set r [expr {$NAME ?? 0}]", "set r [other $n 0]"),
}
OTHER = """proc other {n value} {
    if {[catch {upvar 1 $n v} m]} {error [string map {access read} $m]}
    if {[catch {set v} m]} {
        if {[string match "*list index out of range" $m]} {return $value}
        error [string map [list "\\"v\\"" "\\"$n\\""] $m]
    }
    return $m
}
"""


def script(seed):
    r = random.Random(seed)
    text = [HEAD, OTHER]
    shared = r.random() < .5
    for t in range(260):
        given, written = {}, []
        for k in range(r.choice([1, 2, 2, 2, 3, 3, 4])):
            step = r.choice(STEPS) if k or r.random() < .3 else str(r.randrange(5))
            name, added = r.choice("ij"), r.choice([0, 0, 0, 1, -1, 2])
            if r.random() < .4 or given.get(name, step) != step:
                written.append(step)
            else:
                given[name] = step
                written.append("$" + name + ("%+d" % added if added else ""))
        path = ".".join(written)
        sums = len(re.findall(r"\$[ij][+-]", path))
        # a sum alone is named by its result in an error
        if len(written) == 1 and sums:
            continue
        what = r.choice(list(WAYS))
        if what in ("else", "zero") and (sums > 1 or path.count(".") > 7 or ".." in path or path.startswith(".") or path.endswith(".") or not path):
            continue
        value = r.choice(VALUES)
        before = "unset -nocomplain c u\n    global c u\n" if shared else ""
        before += "    set c [start]\n    set old %s\n" % r.choice(["$c", "{}"])
        before += "".join("    set %s {%s}\n" % (k, v) for k, v in given.items())
        name = "c"
        if r.random() < .25:
            name = "u"
            before += "    upvar 0 c(%s) u\n" % r.choice(LINKS)
        name += "(" + path + ")"
        for way in (0, 1):
            code = WAYS[what][way].replace("NAME", name).replace("VALUE", value)
            if way:
                code = 'set n "%s"\n    %s' % (name, code)
            text.append("proc way%d.%d {} {\n    %s    set r {}\n    set k [catch {\n    %s\n    } m]\n    if {!$k} {set m {}}\n"
                        "    list $k $m $r $c $old\n}\n" % (way, t, before, code))
        text.append('if {[set a [way0.%d]] ne [set b [way1.%d]]} {puts "way0.%d: $a\\nway1.%d: $b"}\n' % (t, t, t, t))
        if shared:
            text.append("unset -nocomplain u c\n")
    return "".join(text) + "puts done\n"


def main():
    shell, first, count = sys.argv[1], int(sys.argv[2]), int(sys.argv[3])
    for seed in range(first, first + count):
        with tempfile.NamedTemporaryFile("w", suffix=".tcl") as f:
            f.write(script(seed))
            f.flush()
            p = subprocess.run([shell, f.name], capture_output=True, text=True, timeout=60)
        if p.stdout != "done\n" or p.stderr or p.returncode:
            sys.exit("path_ways.py: script %d\n%s%s" % (seed, p.stdout[:3000], p.stderr[:1000]))
    print("path_ways.py: %d scripts: ok" % count)


if __name__ == "__main__":
    main()
