#!/usr/bin/env python3
"""dgx_tclc, the compiler of the Tcl scripts of DGX, built for the computer from the sources of DGX: what a build of
ESP-IDF runs to compile the scripts of dgx_tcl_need() (project_include.cmake), into its build directory.

    dgx_tclc_build.py DGX OUT [--static]

DGX is the directory of DGX, OUT the program to write. The compiler of C is that of the computer: the one CC names
when it builds a program that runs here, else cc (gcc on Windows, which MinGW and MSYS2 give; ESP-IDF has none). A
build of ESP-IDF runs it with a PATH that leads first to the tools of the chips, whose unprefixed linker and assembler
build nothing for the computer: when the compiler builds no program that runs, the folders of PATH whose ld or as it
cannot build one with are left out of the PATH it runs with, wherever the tools are installed.

--static links the program with no library of the computer left outside it, so that it runs on another computer of the
same system, one with an older C library too. Where that does not link, the program is built as without the option, and
a line says so.
"""
import os
import subprocess
import sys
import tempfile

EXE = ".exe" if os.name == "nt" else ""


def fails(compiler, env, options=()):
    """Why compiler, run in env with options, builds no program that runs on this computer: '' when it does, None
    when there is no such compiler."""
    with tempfile.TemporaryDirectory() as tmp:
        source, program = os.path.join(tmp, "probe.c"), os.path.join(tmp, "probe" + EXE)
        with open(source, "w") as f:
            f.write("int main(void) { return 0; }\n")
        try:
            run = subprocess.run([compiler, *options, source, "-o", program], capture_output=True, text=True, env=env)
        except OSError:
            return None
        if run.returncode:
            return (run.stderr.strip() or run.stdout.strip() or f"exit code {run.returncode}").splitlines()[0]
        try:
            run = subprocess.run([program], capture_output=True)
        except OSError as e:
            return f"the program it built does not run: {e}"
        return f"the program it built ends with exit code {run.returncode}" if run.returncode else ""


def has_binutils(folder):
    """Whether folder holds an unprefixed linker or assembler, which a compiler may take for its own."""
    return any(os.path.isfile(os.path.join(folder, tool + EXE)) for tool in ("ld", "as"))


def host_compiler():
    """The C compiler of the computer and the environment to run it in, or None and why there is none."""
    path = [p for p in os.environ.get("PATH", "").split(os.pathsep) if p]
    native = "gcc" if os.name == "nt" else "cc"  # MSYS2 and MinGW have gcc, not cc
    given = os.environ.get("CC", "").strip()
    reasons = []
    for compiler in dict.fromkeys(c for c in (given, native) if c):
        why = fails(compiler, os.environ)
        if why == "":
            return compiler, os.environ, None
        if why is None:
            reasons.append(f"no {compiler} on PATH")
            continue
        # the folders whose ld or as builds nothing for the computer with this compiler, as those of a chip
        foreign = [p for p in path if has_binutils(p) and fails(compiler, os.environ, ["-B" + os.path.join(p, "")])]
        env = dict(os.environ, PATH=os.pathsep.join(p for p in path if p not in foreign))
        if foreign and fails(compiler, env) == "":
            return compiler, env, None
        reasons.append(f"{compiler}: {why}")
    return None, None, "; ".join(reasons)


def main(argv):
    static = "--static" in argv[1:]
    argv = argv[:1] + [a for a in argv[1:] if a != "--static"]
    if len(argv) != 3 or any(a.startswith("--") for a in argv[1:]):
        print(__doc__.strip(), file=sys.stderr)
        return 2
    dgx, out = argv[1], argv[2]
    tcl = os.path.join(dgx, "src", "tcl")
    tool = os.path.join(dgx, "tools", "dgx_tclc.c")
    if not os.path.exists(tool):
        print(f"dgx_tclc_build: no {tool}: {dgx} is not a DGX component", file=sys.stderr)
        return 1
    # the interpreter but the queue of FreeRTOS and the commands gpio, which only ESP-IDF builds, as host/dgx_host.mk
    # takes it
    sources = sorted(os.path.join(tcl, f) for f in os.listdir(tcl) if f.endswith(".c") and f not in ("freertos.c", "gpio.c"))
    compiler, env, why = host_compiler()
    if not compiler:
        print(f"dgx_tclc_build: no C compiler of the computer that builds a program that runs here ({why}), to build "
              "dgx_tclc with, the compiler of the Tcl scripts of dgx_tcl_need(): install one, cc (gcc on Windows), or "
              "set CC to it", file=sys.stderr)
        return 1
    command = [compiler, "-std=gnu11", "-O1", "-w", "-I" + os.path.join(dgx, "include"), "-I" + tcl, tool] + sources + ["-o", out, "-lm"]
    if static:
        if fails(compiler, env, ["-static"]) == "" and subprocess.run(command + ["-static", "-s"], capture_output=True, env=env).returncode == 0:
            return 0
        print("dgx_tclc_build: linked with the C library of this computer: the program runs only where that library is as new")
    run = subprocess.run(command, capture_output=True, text=True, env=env)
    if run.returncode:
        print("dgx_tclc_build: dgx_tclc failed to build:\n" + (run.stderr.strip() or run.stdout.strip()), file=sys.stderr)
        return 1
    return 0


if __name__ == "__main__":
    sys.exit(main(sys.argv))
