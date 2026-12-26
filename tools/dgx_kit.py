#!/usr/bin/env python3
"""A kit for making packs for one program, away from its build and from ESP-IDF: a zip to be handed to whoever changes
what a display shows.

    dgx_kit.py DESCRIPTION OUT.zip

A build of ESP-IDF runs it for idf.py <partition>-kit, which KIT of dgx_romfs_create_partition_image() gives
(project_include.cmake), and writes DESCRIPTION: a word and its value a line, # starts a comment.

    dgx DIR                      DGX, whose tools and sources go into the kit
    program NAME NUMBER          the program the packs are for
    partition LABEL              the partition of the pack, its place in the flash and its size
    offset N
    size N
    encrypted 0|1                whether it is written encrypted
    chip NAME                    for esptool
    volume NAME                  of the pack
    align N                      of its files
    names 0|1                    whether a module keeps the names of all its procedures (dgx_tclc -L)
    pack DIR                     the sources of the program's own pack, the sample of the kit
    image FILE                   the pack the build made
    commands FILE                a file of descriptions of commands in C, in the order of the build; more than once
    constants FILE               one of constants of the script; more than once
    library FILE.dgxt            a module of the program that the script calls; more than once
    scale ..., board pixels W H, board mm W H
                                 the display, as in a file of font needs; none if not given
    rules FILE                   dgx_fonts_rules() of the program; none if not given. The kit has them as fonts.rules,
                                 without the sources of fonts that are folders and lists of this computer

The zip has one folder, NAME-NUMBER-kit, with tools/dgx_pack.py at its root, which makes a pack of a folder. The compiler
of scripts and font2c go ready to run, linked where that is possible without the libraries of this computer, and their
sources with them, for another system. The kit makes a pack of its sample before the zip is written. It is refused, with
nothing written, when it cannot, when that pack has other files than the program's own or other bytes in them, and when the sample names a file
by an absolute path, which another computer does not have.
"""
import json
import os
import re
import shutil
import struct
import subprocess
import sys
import tempfile
import zipfile

HERE = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(0, HERE)  # for dgx_romfs, under python -I too
import dgx_romfs  # noqa: E402

EXE = ".exe" if os.name == "nt" else ""
ONE = ("dgx", "program", "partition", "offset", "size", "encrypted", "chip", "volume", "align", "names", "pack", "image")
MANY = ("commands", "constants", "library")
# the words of a file of font needs that name a file
FONT_FILES = ("text", "file", "source", "list", "patch", "rules", "component")
INCLUDE = re.compile(r'^\s*#\s*include\s*[<"]([^>"]+)[>"]', re.M)
ABSOLUTE = re.compile(r"[/\\~]|[A-Za-z]:[/\\]")


class KitError(Exception):
    pass


def read_text(path):
    try:
        with open(path, encoding="utf-8-sig") as f:
            return f.read()
    except OSError as e:
        raise KitError("%s: %s" % (path, e.strerror or e))


def read_description(path):
    d = {word: [] for word in MANY}
    d.update({"scale": None, "pixels": None, "mm": None, "rules": None})
    for number, line in enumerate(read_text(path).splitlines(), 1):
        word, _, value = line.strip().partition(" ")
        value = value.strip()
        if not word or word.startswith("#"):
            continue
        if word in MANY:
            d[word].append(value)
        elif word in ONE or word in ("scale", "rules"):
            d[word] = value
        elif word == "board" and value.split()[0:1] in (["pixels"], ["mm"]) and len(value.split()) == 3:
            d[value.split()[0]] = value.split()[1:]
        else:
            raise KitError("%s:%d: %s: no word of a description of a kit" % (path, number, line.strip()))
    missing = [word for word in ONE if word not in d]
    if missing:
        raise KitError("%s: no %s" % (path, ", ".join(missing)))
    d["program"], _, number = d["program"].partition(" ")
    try:
        d["number"] = int(number)
        for word in ("offset", "size", "align", "encrypted", "names"):
            d[word] = int(d[word], 0)
    except ValueError as e:
        raise KitError("%s: %s" % (path, e))
    return d


def check_paths(path, fonts, seen=()):
    """A file of needs of the sample, those it takes and its rules of fonts: no file named by an absolute path."""
    path = os.path.normpath(path)
    if path in seen or not os.path.isfile(path):
        return
    seen += (path,)
    for number, line in enumerate(read_text(path).splitlines(), 1):
        if fonts:
            word, _, value = line.strip().partition(" ")
            if word == "source" and value.split()[:1] in (["dir"], ["list"]):
                value = value.strip().partition(" ")[2]  # a source of a file of rules
            named = [value.strip()] if word in FONT_FILES else []
        else:
            words = re.findall(r'"([^"]*)"|\'([^\']*)\'|(\S+)', line.split("#")[0])
            named = ["".join(w) for w in words]
        for file in named:
            if ABSOLUTE.match(file):
                raise KitError("%s:%d: %s: an absolute path, which another computer does not have; name the file by its path from the folder of the pack"
                               % (path, number, file))
        if fonts and word == "rules":
            check_paths(os.path.join(os.path.dirname(path), named[0]), fonts, seen)
        if not fonts and named[:1] == ["needs"] and len(named) == 2:
            check_paths(os.path.join(os.path.dirname(path), named[1]), fonts, seen)


def needs_libraries(program):
    """Whether an ELF program of 64 bits names a loader, and so needs the libraries of the computer; False for others."""
    with open(program, "rb") as f:
        head = f.read(64)
        if head[:6] != b"\x7fELF\x02\x01":
            return False
        at, = struct.unpack_from("<Q", head, 32)
        size, count = struct.unpack_from("<HH", head, 54)
        f.seek(at)
        table = f.read(size * count)
    return any(struct.unpack_from("<I", table, i * size)[0] == 3 for i in range(count))


def copy(source, target):
    os.makedirs(os.path.dirname(target), exist_ok=True)
    shutil.copyfile(source, target)


def with_headers(dgx, files):
    """The files, sources of DGX, and the headers of DGX they name and that name one another, by their paths in DGX: of
    a header beside the file that names it, in src/tcl or in include."""
    files = list(files)
    for f in files:
        for name in INCLUDE.findall(read_text(os.path.join(dgx, f))):
            for place in (os.path.dirname(f), os.path.join("src", "tcl"), "include"):
                path = os.path.normpath(os.path.join(place, *name.split("/")))
                if os.path.isfile(os.path.join(dgx, path)):
                    if path not in files:
                        files.append(path)
                    break
    return files


def copy_headers(dgx, root):
    """The headers a font of C is compiled with, those named in the fonts of DGX and by one another."""
    places = ["font2c", "include", os.path.join("host", "stubs")]
    left, seen = ["dgxf_font.h", "esp_log.h"], set()
    for f in os.listdir(os.path.join(dgx, "src", "fonts")):
        if f.endswith(".c"):
            left += INCLUDE.findall(read_text(os.path.join(dgx, "src", "fonts", f)))
    while left:
        name = left.pop()
        for place in places:
            path = os.path.join(dgx, place, *name.split("/"))
            if name not in seen and os.path.isfile(path):
                seen.add(name)
                copy(path, os.path.join(root, "dgx", place, *name.split("/")))
                left += INCLUDE.findall(read_text(path))


def copy_rules(path, target):
    """The rules of the fonts of the program. A source that is a folder or a list of this computer stays out: another
    one does not have it."""
    lines = read_text(path).splitlines()
    for i, line in enumerate(lines):
        words = line.split("#", 1)[0].split()
        if words[:1] == ["source"] and words[1:] != ["system"]:
            lines[i] = "# a source of fonts of the computer the kit was made on"
            print("dgx_kit: %s:%d: %s: not in the kit; a font of the pack that comes from there is named in fonts.needs by source"
                  % (path, i + 1, line.strip()))
    with open(target, "w", encoding="utf-8", newline="\n") as f:
        f.write("\n".join(lines) + "\n")


def ready_programs(fonts, root, work):
    """dgx_tclc and font2c built into bin/ from the sources of the kit, which so prove to be all there; a kit without
    font2c renders fonts only where one can be built."""
    dgx = os.path.join(root, "dgx")
    os.makedirs(os.path.join(root, "bin"))
    tclc = os.path.join(root, "bin", "dgx_tclc" + EXE)
    if subprocess.run([sys.executable, os.path.join(dgx, "tools", "dgx_tclc_build.py"), dgx, tclc, "--static"]).returncode:
        raise KitError("dgx_tclc, the compiler of scripts, is not built, see above")
    try:
        built = fonts.font2c_binary(dgx, work, static=True)
    except fonts.FontsError as e:
        print("dgx_kit: no font2c in the kit: %s. Without FreeType on the computer it is used on, the kit takes the fonts of DGX and ready ones, "
              "and makes none of a font file" % e)
        return
    shutil.copy(built, os.path.join(root, "bin", "font2c" + EXE))
    if needs_libraries(built):
        print("dgx_kit: font2c is linked with the libraries of this computer: it runs only where they are, and are as new")


def fonts_of_dgx(dgx, fonts, root, work):
    """src/fonts of DGX, each font as a file of bytes too, for a computer without a C compiler."""
    source, target = os.path.join(dgx, "src", "fonts"), os.path.join(root, "dgx", "src", "fonts")
    os.makedirs(target)
    cache, of_c = {}, {}
    for f in sorted(os.listdir(source)):
        path = os.path.join(source, f)
        if f.endswith((".c", ".patch.json")) or f == "README.md":
            copy(path, os.path.join(target, f))
        if f.endswith(".c"):
            of_c[fonts.accessor(read_text(path), path)] = path
    made = os.path.join(work, "dgxf")
    try:
        fonts.compile_files(dgx, work, made, {name: (path, fonts.about_of_dgx(dgx, name, os.path.basename(path), cache)) for name, path in of_c.items()})
    except fonts.FontsError as e:
        raise KitError("the fonts of DGX are not made as files: %s" % e)
    for name, path in of_c.items():
        copy(os.path.join(made, name + ".dgxf"), os.path.join(target, os.path.basename(path)[:-2] + ".dgxf"))
    shutil.copytree(os.path.join(source, "licenses"), os.path.join(target, "licenses"))


def put_together(d, root, work):
    """The kit in the folder root."""
    dgx = d["dgx"]
    sys.path.insert(0, os.path.join(dgx, "font2c"))
    import dgx_fonts as fonts
    def left_out(folder, names):
        """The files of editors and systems, whose names begin with a dot; but files/ goes into a pack as it is."""
        inside = os.path.relpath(folder, d["pack"]).split(os.sep)[0]
        return [] if inside == "files" else [n for n in names if n.startswith(".") or n == "__pycache__"]
    shutil.copytree(d["pack"], os.path.join(root, "pack"), ignore=left_out)
    # numbered: two components may have files of one name, and their order is that of the build
    listed = {}
    for word, key, folder, files in (("commands", "commands", "commands", d["commands"]), ("constants", "constants", "commands", d["constants"]),
                                     ("library", "libraries", "libraries", d["library"])):
        start = len(d["commands"]) if word == "constants" else 0
        listed[key] = ["%s/%02d-%s" % (folder, start + i, os.path.basename(f)) for i, f in enumerate(files)]
        for name, f in zip(listed[key], files):
            copy(f, os.path.join(root, *name.split("/")))
    # the tools and the sources of DGX, laid out as in DGX
    tcl = os.path.join("src", "tcl")
    for f in [os.path.join("tools", t) for t in ("dgx_images.py", "dgx_romfs.py", "dgx_tclc_build.py", "dgx_tclc.c")] \
            + [os.path.join("font2c", t) for t in ("dgx_fonts.py", "font2c.c", "dgxf_write.h", "dgxf_font.h")] \
            + ["LICENSE"] + with_headers(dgx, [os.path.join(tcl, f) for f in sorted(os.listdir(os.path.join(dgx, tcl))) if f.endswith((".c", ".h"))]):
        copy(os.path.join(dgx, f), os.path.join(root, "dgx", f))
    # of the libraries that are in the programs of bin/
    shutil.copytree(os.path.join(dgx, "tools", "kit", "licenses"), os.path.join(root, "licenses"))
    copy_headers(dgx, root)
    if d["rules"]:
        copy_rules(d["rules"], os.path.join(root, "fonts.rules"))
    ready_programs(fonts, root, work)
    fonts_of_dgx(dgx, fonts, root, work)
    version = re.search(r'^version:\s*"?([^"\s]+)', read_text(os.path.join(dgx, "idf_component.yml")), re.M)
    kit = {k: d[k] for k in ("program", "number", "partition", "offset", "size", "chip", "volume", "align", "scale", "pixels", "mm")}
    kit.update(listed, rules="fonts.rules" if d["rules"] else None, encrypted=bool(d["encrypted"]), names=bool(d["names"]), dgx=version.group(1) if version else "")
    with open(os.path.join(root, "kit.json"), "w", encoding="utf-8", newline="\n") as f:
        json.dump(kit, f, ensure_ascii=False, indent=2, sort_keys=True)
        f.write("\n")
    copy(os.path.join(dgx, "tools", "dgx_pack.py"), os.path.join(root, "dgx_pack.py"))
    words = {"PROGRAM": d["program"], "NUMBER": str(d["number"]), "PARTITION": d["partition"], "SIZE": str(d["size"]), "OFFSET": "0x%x" % d["offset"],
             "CHIP": d["chip"], "ENCRYPT": "--encrypt " if d["encrypted"] else "", "DGX": kit["dgx"]}
    for f in ("README.md", "README-ru.md"):
        text = re.sub("@([A-Z]+)@", lambda m: words[m.group(1)], read_text(os.path.join(dgx, "tools", "kit", f)))
        with open(os.path.join(root, f), "w", encoding="utf-8", newline="\n") as out:
            out.write(text)


def try_out(d, root, work):
    """The kit makes a pack of its sample, of the files the pack of the program has, byte for byte but for the module: it
    has the name of the folder in it, and of a release build no tables of lines."""
    sample = os.path.join(work, "sample.rom")
    done = subprocess.run([sys.executable, os.path.join(root, "dgx_pack.py"), os.path.join(root, "pack"), "-o", sample], cwd=work,
                          stdout=subprocess.PIPE, stderr=subprocess.PIPE, encoding="utf-8", errors="replace")
    told = done.stderr.replace(os.path.join(root, "pack"), d["pack"])
    if done.returncode:
        sys.stderr.write("".join(line + "\n" for line in told.splitlines() if not line.startswith("dgx_pack: " + sample)))
        raise KitError("the kit makes no pack of %s, see above" % d["pack"])
    sys.stderr.write(told)
    try:
        packs = []
        for path in (d["image"], sample):
            with open(path, "rb") as f:
                packs.append({name: data for name, (_, data) in dgx_romfs.read(f.read()).files.items()})
    except (OSError, dgx_romfs.RomfsError) as e:
        raise KitError("%s: %s" % (d["image"], getattr(e, "strerror", None) or e))
    theirs, ours = packs
    told = ["only the pack of the program has " + ", ".join(sorted(set(theirs) - set(ours)))] if set(theirs) - set(ours) else []
    told += ["only the one the kit makes has " + ", ".join(sorted(set(ours) - set(theirs)))] if set(ours) - set(theirs) else []
    told += ["%s is not the same in both" % name for name in sorted(set(theirs) & set(ours)) if name != "tcl/main.dgxt" and theirs[name] != ours[name]]
    if told:
        raise KitError("the pack of the program and the one the kit makes of %s differ: %s; the program has to take the files of that folder, its "
                       "images.needs and fonts.needs" % (d["pack"], "; ".join(told)))


def archive(root, out):
    """The folder root as a zip, the same bytes for the same files whenever it is made."""
    name = os.path.basename(root)
    files = sorted(os.path.relpath(os.path.join(base, f), root).replace(os.sep, "/") for base, _, names in os.walk(root) for f in names)
    new = out + ".new"
    with zipfile.ZipFile(new, "w", zipfile.ZIP_DEFLATED, compresslevel=9) as z:
        for f in files:
            info = zipfile.ZipInfo("%s/%s" % (name, f), (1980, 1, 1, 0, 0, 0))
            info.compress_type = zipfile.ZIP_DEFLATED
            info.create_system = 3  # the rights below are those of Unix, whatever made the zip
            info.external_attr = (0o100755 if f.startswith("bin/") or f == "dgx_pack.py" else 0o100644) << 16
            with open(os.path.join(root, *f.split("/")), "rb") as source:
                z.writestr(info, source.read())
    os.replace(new, out)


def main(argv):
    if len(argv) != 3:
        print(__doc__.strip(), file=sys.stderr)
        return 2
    sys.dont_write_bytecode = True
    out = os.path.abspath(argv[2])
    try:
        d = read_description(argv[1])
        if not os.path.isfile(os.path.join(d["pack"], "main.tcl")):
            raise KitError("no main.tcl in %s, the folder of the pack" % d["pack"])
        check_paths(os.path.join(d["pack"], "images.needs"), False)
        check_paths(os.path.join(d["pack"], "fonts.needs"), True)
        with tempfile.TemporaryDirectory(prefix="dgx-kit-") as work:
            root = os.path.join(work, "%s-%d-kit" % (d["program"], d["number"]))
            os.makedirs(root)
            scratch = os.path.join(work, "work")
            os.makedirs(scratch)
            put_together(d, root, scratch)
            try_out(d, root, scratch)
            archive(root, out)
    except (KitError, OSError) as e:
        print("dgx_kit: %s" % e, file=sys.stderr)
        if os.path.isfile(out):
            print("dgx_kit: %s is not written; the one there is of an earlier run" % out, file=sys.stderr)
        return 1
    print("%s: %d bytes, the kit for the packs of %s %d" % (out, os.path.getsize(out), d["program"], d["number"]))
    return 0


if __name__ == "__main__":
    sys.exit(main(sys.argv))
