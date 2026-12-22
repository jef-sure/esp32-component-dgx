#!/usr/bin/env python3
"""A pack for a display, made of a folder: the command of a kit, which the build of the display's program makes.

    python3 dgx_pack.py FOLDER [-o FILE] [--version V]

FOLDER has:

    main.tcl         the script the program runs; every other .tcl beside it is taken before it, in the order of names
    images.needs     the pictures, a line each: icon PNG icon.png BITS 4 MASK
    fonts.needs      the fonts
    files/           what goes into the pack as it is

Only main.tcl has to be there. FILE is the pack, <partition>.rom in the current folder if not given, and V its version,
which the program may show. Beside FILE comes fonts-used.txt, the fonts of the pack and their licenses. When something in
the folder is wrong, that is told, FILE stays as it was, and the exit code is 1; it is 2 for a wrong command.

The file lies at the root of the kit and takes everything from beside it: what kit.json says of the program, the
compiler of scripts and font2c in bin/, the commands of the program in commands/ and libraries/, the tools of DGX in dgx/.
A program of bin/ that does not run on this computer is built from the sources in dgx/, by the C compiler of the computer.
tools/dgx_kit.py of DGX puts a kit together. README.md of the kit tells how to use it.
"""
import argparse
import json
import os
import shlex
import shutil
import subprocess
import sys
import tempfile

KIT = os.path.dirname(os.path.abspath(__file__))
EXE = ".exe" if os.name == "nt" else ""
FONTS_USED = "fonts-used.txt"
FONTS_HEAD = b"# The fonts of this program: "  # as dgx_fonts.py begins it
# the tools write no __pycache__ into the kit, and read and print UTF-8 on every system
ENV = dict(os.environ, PYTHONDONTWRITEBYTECODE="1", PYTHONUTF8="1")


class PackError(Exception):
    """What is wrong, for the person who makes the pack; empty when a tool has told it already."""


def in_kit(*parts):
    return os.path.join(KIT, *parts)


def run(command, cwd=None):
    """A tool run; what it says of a mistake goes to stderr as it is."""
    try:
        done = subprocess.run(command, cwd=cwd, env=ENV, stdout=subprocess.PIPE, stderr=subprocess.PIPE, encoding="utf-8", errors="replace")
    except OSError as e:
        raise PackError("%s does not run: %s" % (command[0], e.strerror or e))
    sys.stderr.write(done.stderr)
    if done.returncode:
        if not done.stderr.strip():
            sys.stderr.write(done.stdout)
        raise PackError()


def output_of(command):
    """(exit code, what it printed), or None when the program does not start."""
    try:
        done = subprocess.run(command, env=ENV, stdout=subprocess.PIPE, stderr=subprocess.STDOUT, encoding="utf-8", errors="replace")
    except OSError:
        return None
    return done.returncode, done.stdout


def executable(name):
    """The path of a program of bin/, with the right to execute, which some programs that unpack archives drop."""
    path = in_kit("bin", name + EXE)
    if os.path.isfile(path) and not os.access(path, os.X_OK):
        try:
            os.chmod(path, os.stat(path).st_mode | 0o111)
        except OSError:
            pass  # it does not run then, which is seen by a trial
    return path


def program(name, runs, work):
    """The program of bin/ that runs(its path) here, or a copy of it in work, as nothing starts from a disk mounted
    without the right to execute; None when neither runs."""
    path = executable(name)
    if runs(path):
        return path
    moved = os.path.join(work, "bin", name + EXE)
    try:
        os.makedirs(os.path.dirname(moved), exist_ok=True)
        shutil.copyfile(path, moved)
        os.chmod(moved, 0o755)
    except OSError:
        return None
    return moved if runs(moved) else None


def script_compiler(work):
    """dgx_tclc of the kit; built from the sources of the kit, once, when the one there is does not run here."""
    trial = os.path.join(work, "trial.tcl")
    open(trial, "w").close()
    found = program("dgx_tclc", lambda path: (output_of([path, trial]) or (1,))[0] == 0, work)
    if found:
        return found
    path = in_kit("bin", "dgx_tclc" + EXE)
    print("bin/dgx_tclc does not run on this computer: building it from the sources of the kit, once")
    sys.stdout.flush()
    built = os.path.join(work, "dgx_tclc" + EXE)
    run([sys.executable, in_kit("dgx", "tools", "dgx_tclc_build.py"), in_kit("dgx"), built])
    try:
        os.makedirs(in_kit("bin"), exist_ok=True)
        if os.path.exists(path):
            os.remove(path)
        shutil.copy(built, path)
    except OSError as e:
        print("bin/dgx_tclc cannot be written (%s): it will be built again the next time" % (e.strerror or e))
    return built


def compile_scripts(kit, folder, work):
    """The .tcl of the folder as one module, work/tcl/main.dgxt. The module and its errors name a script by the folder
    and its name, wherever the command is run."""
    # without the files of editors and systems, whose names begin with a dot
    scripts = sorted(f for f in os.listdir(folder) if f.endswith(".tcl") and f != "main.tcl" and f[0] != "." and os.path.isfile(os.path.join(folder, f)))
    parent, name = os.path.split(folder)
    # every command is in the program, one whose name a script makes when it runs too: -k ALL
    command = [script_compiler(work), "-k", "ALL"]
    for path in kit["commands"]:
        command += ["-c", in_kit(*path.split("/"))]
    for path in kit["libraries"]:
        command += ["-m", in_kit(*path.split("/"))]
    if kit["names"]:
        command.append("-L")
    for path in kit["constants"]:
        command += ["-c", in_kit(*path.split("/"))]
    os.makedirs(os.path.join(work, "tcl"))
    run(command + ["-o", os.path.join(work, "tcl", "main.dgxt")] + ["%s/%s" % (name, f) for f in scripts + ["main.tcl"]], cwd=parent)
    index = os.path.join(work, "tcl", "dgx_tcl-files.txt")
    with open(index, "w") as f:
        f.write("main main.dgxt %s\n" % kit["partition"])
    return index


def make_needs(kit, needs, command, index):
    """The files of a file of needs made by a tool; its list, once every need goes into the pack of this program."""
    display = []
    for option, words in (("--pixels", kit["pixels"]), ("--mm", kit["mm"]), ("--scale", kit["scale"] and kit["scale"].split())):
        if words:
            display += [option, *words]
    run([sys.executable, *command, "--romfs", kit["partition"], *display])
    with open(index, encoding="utf-8") as f:
        for line in f:
            need, _, partition = line.split()
            if partition != kit["partition"]:
                need = need[len("dgx_font_"):] if need.startswith("dgx_font_") else need
                raise PackError("%s: the need %s goes into the pack of the partition %s, and the program has one pack, %s"
                                % (needs, need, partition, kit["partition"]))
    return index


def has_needs(path, settings=()):
    """Whether a file of needs is there and has more than comments and lines that begin with one of the words settings."""
    if not os.path.exists(path):
        return False
    with open(path, encoding="utf-8-sig", errors="replace") as f:
        return any(line.strip() and not line.strip().startswith("#") and line.split()[0] not in settings for line in f)


def put(packed, fonts, out):
    """The pack as the file out, and fonts, the list of its fonts, beside it, or none left there of another pack. The
    pack is the last to be put in place, and whole: until then the file that was there stays."""
    listing = os.path.join(os.path.dirname(out), FONTS_USED)
    try:
        shutil.copyfile(packed, out + ".new")
        if fonts:
            shutil.copyfile(fonts, listing + ".new")
            os.replace(listing + ".new", listing)
        elif os.path.isfile(listing):
            with open(listing, "rb") as f:
                made_here = f.read(len(FONTS_HEAD)) == FONTS_HEAD
            if made_here:
                os.remove(listing)
        os.replace(out + ".new", out)
    finally:
        for left in (out + ".new", listing + ".new"):
            if os.path.isfile(left):
                os.remove(left)


def make(kit, folder, out, version):
    """The pack of folder written as the file out; its size."""
    if os.path.isdir(out):
        raise PackError("%s is a folder; -o takes the name of a file" % out)
    if not os.path.isfile(os.path.join(folder, "main.tcl")):
        raise PackError("no main.tcl in %s" % (os.path.basename(folder) or folder))
    with tempfile.TemporaryDirectory(prefix="dgx-pack-") as work:
        lists = ["tcl:%s:%s" % (kit["partition"], compile_scripts(kit, folder, work))]
        needs = os.path.join(folder, "images.needs")
        if has_needs(needs):
            made = os.path.join(work, "images")
            lists.append("pictures:%s:%s" % (kit["partition"], make_needs(
                kit, needs, [in_kit("dgx", "tools", "dgx_images.py"), "build", needs, made, "--no-assets"], os.path.join(made, "dgx_images-files.txt"))))
        needs = os.path.join(folder, "fonts.needs")
        fonts = None
        if has_needs(needs, ("rules", "scale", "board")):
            made = os.path.join(work, "fonts")
            command = [in_kit("dgx", "font2c", "dgx_fonts.py"), "build", needs, made, "--component", in_kit("dgx")]
            with open(needs, encoding="utf-8-sig", errors="replace") as f:
                own_rules = any(line.split()[:1] == ["rules"] for line in f)
            if kit["rules"] and not own_rules:
                command += ["--rules", in_kit(kit["rules"])]
            font2c = program("font2c", lambda path: "Usage" in (output_of([path]) or (1, ""))[1], work)
            if font2c:
                command += ["--font2c", font2c]
            # else dgx_fonts.py builds one, if a need asks for it
            lists.append("fonts:%s:%s" % (kit["partition"], make_needs(kit, needs, command, os.path.join(made, "dgx_fonts-files.txt"))))
            fonts = os.path.join(made, FONTS_USED)
        files = os.path.join(folder, "files")
        command = [sys.executable, in_kit("dgx", "tools", "dgx_romfs.py"), "pack", files if os.path.exists(files) else "-", os.path.basename(out),
                   "--volume", kit["volume"], "--align", str(kit["align"]), "--max", str(kit["size"]), "--program", "%s %d" % (kit["program"], kit["number"])]
        if version is not None:
            command += ["--version", version]
        for item in lists:
            command += ["--list", item]
        packed = os.path.join(work, "pack")
        os.makedirs(packed)
        run(command, cwd=packed)
        put(os.path.join(packed, os.path.basename(out)), fonts, out)
        return os.path.getsize(out), bool(fonts)


def quoted(name, windows):
    """A name as a word of a command to be typed: the shell of Windows takes no single quotes."""
    return subprocess.list2cmdline([name]) if windows else shlex.quote(name)


def main(argv):
    for stream in (sys.stdout, sys.stderr):
        if hasattr(stream, "reconfigure"):
            stream.reconfigure(encoding="utf-8", errors="replace")
    ap = argparse.ArgumentParser(description="A pack for the display, made of a folder; README.md beside this file tells more")
    ap.add_argument("folder", help="the folder of the pack: main.tcl, images.needs, fonts.needs, files/")
    ap.add_argument("-o", metavar="FILE", help="the pack to write; the name of its partition with .rom, here, if not given")
    ap.add_argument("--version", metavar="V", help="the version of the pack, which the program may show")
    args = ap.parse_args(argv[1:])
    if not os.path.isdir(args.folder):
        ap.error("no folder %s" % args.folder)
    name = args.o
    try:
        try:
            with open(in_kit("kit.json"), encoding="utf-8") as f:
                kit = json.load(f)
        except (OSError, ValueError) as e:
            raise PackError("%s: %s; dgx_pack.py is run from the folder of its kit, where kit.json is" % (in_kit("kit.json"), getattr(e, "strerror", None) or e))
        name = name or kit["partition"] + ".rom"
        size, fonts = make(kit, os.path.abspath(args.folder), os.path.abspath(name), args.version)
    except (PackError, OSError) as e:
        if str(e):
            print("dgx_pack: %s" % e, file=sys.stderr)
        if name:
            print("dgx_pack: %s is not written%s" % (name, "; the one there is of an earlier run" if os.path.isfile(name) else ""), file=sys.stderr)
        return 1
    version = ", version %s" % args.version if args.version is not None else ""
    print("%s: %d bytes of %d%s, for %s %d" % (name, size, kit["size"], version, kit["program"], kit["number"]))
    if fonts:
        print("fonts-used.txt beside it: its fonts and their licenses; make sure you may use every one of them")
    print("From an SD card, if the program takes packs from one: copy it to the card")
    print("By cable: esptool --chip %s write-flash %s0x%x %s" % (kit["chip"], "--encrypt " if kit["encrypted"] else "", kit["offset"], quoted(name, os.name == "nt")))
    return 0


if __name__ == "__main__":
    sys.exit(main(sys.argv))
