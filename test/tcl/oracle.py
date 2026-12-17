#!/usr/bin/env python3
#
# oracle.py
#
#  Runs the cases of the Tcl interpreter of DGX in tclsh 8.6 and checks
#  that Tcl gives what each case wants: the result, the message of the
#  error, and the lines puts writes. A case marked [dgx], which shows a
#  difference from Tcl 8.6, one marked [no compiler], which runs as in a
#  firmware without the compiler on the chip, and a case of an error of
#  compiling are not run. The format of the cases is told in run_cases.c; the modules of a
#  case run as one file.
#
#    oracle.py file.cases ...
#
#  Without tclsh8.6 the check is skipped with a message.
#  Copyright (c) 2026 Anton Petrusevich
#      Author: Anton Petrusevich

import concurrent.futures
import os
import shutil
import subprocess
import sys
import tempfile

# Runs a case as tclsh runs a file: sourced at the global level, from a
# procedure of its own so that its variables do not meet those of the case.
# A return there ends the file with the code it gives; a code other than
# ok and error is then the error tclsh reports for it.
DRIVER = r'''
proc oracle_run {path out} {
    fconfigure stdout -translation lf -encoding utf-8 -buffering none
    fconfigure stderr -translation lf -encoding utf-8 -buffering none
    set code [catch {uplevel #0 [list source -encoding utf-8 $path]} result]
    switch -- $code {
        0 - 1 {}
        3 {set code 1; set result {invoked "break" outside of a loop}}
        4 {set code 1; set result {invoked "continue" outside of a loop}}
        default {set result "command returned bad code: $code"; set code 1}
    }
    set o [open $out w]
    fconfigure $o -encoding utf-8 -translation lf
    puts -nonewline $o "$code\n$result"
    close $o
}
oracle_run [lindex $argv 0] [lindex $argv 1]
'''


class Case:
    def __init__(self, path, line, name, dgx):
        self.path, self.line, self.name, self.dgx = path, line, name, dgx
        self.script, self.expect, self.output = [], None, None
        self.want = "result"


def read_cases(path):
    cases, case, part = [], None, 0
    with open(path, encoding="utf-8") as f:
        lines = f.read().split("\n")
    for number, line in enumerate(lines, 1):
        if line.startswith("### "):
            head = line[4:].split(":", 1)[0]
            dgx = " [dgx]" in head or " [no compiler]" in head
            case = Case(path, number, head.replace(" [dgx]", "").replace(" [no compiler]", ""), dgx)
            cases.append(case)
            part = 1
            continue
        if case is None:
            continue
        if part <= 2 and line[:3] in (">>>", "!!!", "!!c"):
            want = {">>>": "result", "!!!": "error", "!!c": "compile"}[line[:3]]
            text = line[4:] if line[3:4] == " " else line[3:]
            case.expect = text if part == 1 else case.expect + "\n" + text
            case.want, part = want, 2
            continue
        if part <= 2 and line == "---":
            case.output, part = [], 3
            continue
        if part == 1 and line == "===":
            # the modules of a case run one after another, as one file does
            continue
        if part == 1:
            case.script.append(line)
        elif part == 3:
            case.output.append(line)
    for case in cases:
        while case.script and case.script[-1] == "":
            case.script.pop()
        out = "\n".join(case.output or [])
        case.output_text = out.rstrip("\n")
    return cases


def run(tclsh, driver, case):
    """runs a case in tclsh: None when Tcl gives what it wants, else what Tcl gives"""
    with tempfile.TemporaryDirectory() as d:
        script, result = os.path.join(d, "case.tcl"), os.path.join(d, "result")
        with open(script, "w", encoding="utf-8") as f:
            f.write("\n".join(case.script) + "\n")
        try:
            p = subprocess.run([tclsh, driver, script, result], stdout=subprocess.PIPE, stderr=subprocess.STDOUT, timeout=60)
        except subprocess.TimeoutExpired:
            return "no end within 60 s"
        output = p.stdout.decode("utf-8", "replace").rstrip("\n")
        if not os.path.exists(result):
            return "no result; tclsh wrote: " + output
        with open(result, encoding="utf-8", errors="replace") as f:
            code, _, text = f.read().partition("\n")
    got = "result" if code == "0" else "error" if code == "1" else "code " + code
    want = case.expect if case.expect is not None else ""
    if got == case.want and text == want and output == case.output_text:
        return None
    message = '%s "%s"' % (got, text)
    if output:
        message += ' and output "%s"' % output
    return message


def main():
    paths = sys.argv[1:]
    tclsh = shutil.which("tclsh8.6")
    if not tclsh:
        print("oracle.py: no tclsh8.6, the cases are not checked against Tcl 8.6")
        return 0
    cases = [c for p in paths for c in read_cases(p)]
    checked = [c for c in cases if not c.dgx and c.want != "compile"]
    failed = 0
    with tempfile.TemporaryDirectory() as d:
        driver = os.path.join(d, "driver.tcl")
        with open(driver, "w", encoding="utf-8") as f:
            f.write(DRIVER)
        with concurrent.futures.ThreadPoolExecutor(max_workers=os.cpu_count() or 4) as pool:
            results = list(pool.map(lambda c: run(tclsh, driver, c), checked))
    for case, got in zip(checked, results):
        if got is None:
            continue
        failed += 1
        want = '%s "%s"' % (case.want, case.expect if case.expect is not None else "")
        if case.output_text:
            want += ' and output "%s"' % case.output_text
        print('%s:%d: case %s: wants %s\n    tclsh gives %s' % (case.path, case.line, case.name, want, got), file=sys.stderr)
    print("oracle.py: %d cases, %d checked against tclsh 8.6, %d marked [dgx] or of compiling%s"
          % (len(cases), len(checked), len(cases) - len(checked), ", %d differ" % failed if failed else ": ok"))
    return 1 if failed else 0


if __name__ == "__main__":
    sys.exit(main())
