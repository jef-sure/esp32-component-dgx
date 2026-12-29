#!/usr/bin/env python3
"""What the firmware of test/tcl_firmware holds, read from the symbols of its ELF after it is built.

    check.py BUILD_DIR

The script blink.tcl calls one command of the core, puts, two commands lamp of the extension, the command bulb with
the subcommand configure of its class, and the command of the set shade; the firmware keeps only those of the core and of the sets, not the
subcommand level of the class, and nothing of DGX but the interpreter and the module: no command dgx either. The script draw.tcl of a build with TCL_FIRMWARE_DRAW calls three commands dgx, a line, the size of the screen and
the size of a picture the program lends; the firmware keeps those of the set and no other, no command of the core, nothing of
the set lamp, and of the rest of DGX no font, no JPEG, no curve, no chart and nothing that draws a picture, whatever the program
and the line take of it. The commands of the core are those of DGXT_CORES
of src/tcl/code.h; the build lists those the module calls in dgx_tcl/<module>.used. Neither script uses
the fields of an owner, classes or objects, classes below classes in C or the methods C calls, and the firmware keeps nothing of them,
nor of the ring of their messages; neither calls eval or uplevel, and the firmware keeps
nothing of what runs a text or a list as they do; neither calls trace, and the firmware keeps nothing of what runs the
traces of variables; neither calls binary, and the firmware keeps nothing of it; neither
makes an int64_t, and the firmware keeps nothing of the integers of 64 bits.

A build with DGX_TCL_RELEASE makes the module without its tables of lines, the flag of that in its header, and writes
the tables beside it, dgx_tcl/<module>.lines; any other build makes the module with them, and no such file. Every build
writes the list of the procedures and the classes of the module beside it, dgx_tcl/<module>.procs.
"""
import json
import os
import re
import struct
import subprocess
import sys

DGX = os.path.join(os.path.dirname(os.path.abspath(__file__)), "..", "..")

# what the script calls, and commands of the core and of the set it does not call, named here so that a list of
# what is kept that has grown to every command is noticed even when blink.used says so too
CALLED = {"dgxt_core_puts", "lamp_set", "lamp_count", "lamp_bulb", "lamp_bulb_configure", "shade_set"}
NOT_CALLED = {"dgxt_cmd_format", "dgxt_cmd_scan", "dgxt_cmd_lsort", "dgxt_cmd_dict", "dgxt_cmd_string", "dgxt_core_lindex", "dgxt_cmd_binary",
              "lamp_get", "lamp_fade", "lamp_name", "lamp_bulb_level", "dgx_tcl_esp_log_info", "dgx_tcl_esp_log_level"}

# what runs the variables of classes and the fields of an owner, which neither script uses (src/tcl/dgx_tcl_build.h)
OWNER = ("dgxt_owner_ops", "owner_insn", "check_owner")
# what runs the classes of a module, which neither script defines
CLASSES = ("dgxt_class_ops", "class_slot", "class_has", "dgxt_unit_classes_ok", "class_enters")
# what runs the objects a script makes, of a class of a module or of a class in C, which neither script makes; and my, next
# and self of a text compiled while a method runs, which a firmware without the compiler on the chip leaves out besides
OBJECTS = ("dgxt_object_ops", "object_call", "object_insn", "oo_make", "dgxt_oo_new", "dgxt_object_name", "dgxt_ooclass_named", "oo_helper")
# what runs the classes of a module below classes in C, which neither script has (dgxt_cbase_ops_t of dgx_tcl_build.h)
CBASE = ("dgxt_cbase_ops", "cbase_make", "cbase_method", "cbase_slot", "cbase_usage", "dgxt_object_attach", "dgxt_object_unmade",
         "dgxt_instance_attach")
# what runs the methods C calls, and the ring of their messages, which neither the scripts nor the program use
CALLS = ("dgxt_call_ops", "calls_take", "calls_drop", "calls_start", "method_start", "dgx_tcl_method_start", "dgx_tcl_method_post",
         "dgx_tcl_ring_init", "ring_reserve", "ring_take")
# what runs a text or a list as eval and uplevel run one, reached from their functions alone, which neither script calls
EVAL = ("run_text", "run_up", "list_run")
# what runs the traces of variables, which only trace add leads to (dgxt_trace_ops_t), and neither script calls trace
TRACE = ("trace_written", "trace_go", "run_traces")
# the integers of 64 bits, which only what makes one leads to (dgxt_wide_ops_t), and neither script makes one
WIDE = ("wide_binary", "wide_make", "wide_fn", "dgxt_wide_ops")

# the same of draw.tcl: the commands dgx it calls, and the functions of DGX that draw a line and read a picture
DRAW_CALLED = {"dgx_tcl_draw_line", "dgx_draw_line", "dgx_tcl_draw_size", "dgx_tcl_image_image_size", "dgx_image_file_picture"}
DRAW_NOT_CALLED = {"dgx_tcl_draw_fill", "dgx_tcl_draw_pixel_set", "dgx_tcl_draw_rect", "dgx_tcl_draw_circle", "dgx_tcl_draw_text_draw",
                   "dgx_tcl_draw_display_on", "dgx_tcl_draw_display_turn", "dgx_tcl_draw_ellipse", "dgx_tcl_draw_ring", "dgx_tcl_draw_polygon", "dgx_tcl_draw_text_size", "dgx_tcl_draw_batch",
                   "dgx_tcl_vscreen_vscreen_new", "dgx_tcl_vscreen_vscreen_copy", "dgx_tcl_vscreen_pixel_get",
                   "dgx_tcl_vscreen_vscreen_destroy", "dgx_tcl_draw_memory", "lamp_set", "lamp_get", "lamp_count", "lamp_fade", "lamp_name",
                   "lamp_bulb", "lamp_bulb_configure", "lamp_bulb_level", "shade_set", "dgxt_core_puts", "dgxt_cmd_format"}
# what a script of dgx line, dgx size and dgx image size must not bring: fonts and text, handwriting, JPEG, curves, the strokes of the pen,
# the other commands of pictures and what draws them, and charts
# A line of a width or with paint is drawn by the strokes of the pen and the shapes of DGX, which dgx line keeps for its
# options, so those are not among them.
DRAW_NEVER = ("dgx_font_", "dgx_hw_", "dgx_utf8_", "dgx_jpeg_", "dgx_jd_", "dgx_bezier", "dgx_draw_bezier", "dgx_draw_arc",
              "dgx_fill_ring", "dgx_draw_wedge", "dgx_draw_texture", "dgx_scroll", "dgx_morph", "dgx_image_blit", "dgx_image_file_image",
              "dgx_image_file_colors", "dgx_image_file_frame", "dgx_image_file_delay", "dgx_tcl_image_image_draw",
              "dgx_tcl_image_image_count", "dgx_tcl_image_image_delay", "dgx_tcl_image_image_frame", "dgx_tcl_morphs_", "dgx_tcl_writings_", "dgx_tcl_strokes_", "dgx_tcl_jpegs_", "dgx_chart_", "dgx_tcl_charts_", "dgx_tcl_chart_type")


def symbols(build):
    """the names the ELF defines"""
    with open(os.path.join(build, "project_description.json"), encoding="utf-8") as f:
        elf = os.path.join(build, json.load(f)["app_elf"])
    nm = None
    with open(os.path.join(build, "CMakeCache.txt"), encoding="utf-8") as f:
        for line in f:
            if line.startswith("CMAKE_NM:"):
                nm = line.split("=", 1)[1].strip()
    if not nm:
        sys.exit(f"check.py: no CMAKE_NM in {build}/CMakeCache.txt")
    out = subprocess.run([nm, "--defined-only", elf], capture_output=True, text=True, check=True).stdout
    return {line.split()[-1] for line in out.splitlines() if line.strip()}


def lines_failures(build, module):
    """what is wrong with the tables of lines of the module: in it, as the build is not one for release, or beside it"""
    # the header ESP-IDF writes into every build directory; the sdkconfig itself lies in the project or in the build
    with open(os.path.join(build, "config", "sdkconfig.h"), encoding="utf-8") as f:
        release = "#define CONFIG_DGX_TCL_RELEASE 1" in f.read().splitlines()
    with open(os.path.join(build, "dgx_tcl", module + ".dgxt"), "rb") as f:
        head = f.read(16)
    # the header: DGXT, the version and the scripts, the size, the flags; DGXT_UNIT_NOLINES is 1
    nolines = len(head) == 16 and head[:4] == b"DGXT" and struct.unpack_from("<I", head, 12)[0] & 1 == 1
    beside = os.path.exists(os.path.join(build, "dgx_tcl", module + ".lines"))
    failed = []
    if nolines != release:
        failed.append(f"{module}.dgxt " + ("keeps its tables of lines in a release build" if release else "has no tables of lines"))
    if beside != release:
        failed.append(f"dgx_tcl/{module}.lines " + ("is missing in a release build" if release else "is there in a build that is no release"))
    return failed


def procs_failures(build, module):
    """what is wrong with the list of the procedures and classes beside the module: empty, as neither script has any"""
    path = os.path.join(build, "dgx_tcl", module + ".procs")
    if not os.path.exists(path):
        return [f"dgx_tcl/{module}.procs is missing"]
    with open(path, encoding="utf-8") as f:
        text = f.read()
    return [f"dgx_tcl/{module}.procs lists what the script does not have: {text!r}"] if text else []


def main(argv):
    if len(argv) != 2:
        print(__doc__.strip(), file=sys.stderr)
        return 2
    build = argv[1]
    names = symbols(build)
    with open(os.path.join(DGX, "src", "tcl", "code.h"), encoding="utf-8") as f:
        core = dict(re.findall(r"^    X\((\w+), .*, (dgxt_\w+)\)", f.read(), re.M))
    if len(core) < 30:
        print("check.py: the reading of DGXT_CORES of code.h is broken")
        return 1
    draw = os.path.exists(os.path.join(build, "dgx_tcl", "draw.used"))
    with open(os.path.join(build, "dgx_tcl", "draw.used" if draw else "blink.used"), encoding="utf-8") as f:
        used = {line.split(None, 1)[1].strip() for line in f if line.startswith("core ")}
    # the list names a command the compiler writes with spaces, "dict get"; "dict for pairs" is DICT_PAIRS
    spelt = {name: {"DICT_PAIRS": "dict for pairs", "INT64": "int64_t"}.get(name, name.lower().replace("_", " ")) for name in core}
    # a command and those of its subcommands are kept together
    commands = {name.split()[0] for name in used}
    kept = {fn for name, fn in core.items() if spelt[name].split()[0] in commands}
    failed = []
    for fn in sorted((DRAW_CALLED if draw else CALLED) | kept):
        if fn not in names:
            failed.append(f"{fn}, which the script calls, is not in the firmware")
    for fn in sorted((set(core.values()) - kept) | (DRAW_NOT_CALLED if draw else NOT_CALLED)):
        if fn in names:
            failed.append(f"{fn} is in the firmware, and the script does not call it")
    # no set of the firmware has an owner and no script has a class: what runs the fields of an owner and the classes stays out
    for fn in OWNER:
        if fn in names:
            failed.append(f"{fn} is in the firmware, which uses no fields of an owner")
    for fn in CLASSES:
        if fn in names:
            failed.append(f"{fn} is in the firmware, whose scripts have no class")
    for fn in OBJECTS:
        if fn in names:
            failed.append(f"{fn} is in the firmware, whose scripts make no object")
    for fn in CBASE:
        if fn in names:
            failed.append(f"{fn} is in the firmware, whose scripts have no class below a class in C")
    for fn in CALLS:
        if fn in names:
            failed.append(f"{fn} is in the firmware, which calls no method from C")
    for fn in EVAL:
        if fn in names:
            failed.append(f"{fn} is in the firmware, whose scripts call neither eval nor uplevel")
    for fn in TRACE:
        if fn in names:
            failed.append(f"{fn} is in the firmware, whose scripts do not call trace")
    for fn in WIDE:
        if fn in names:
            failed.append(f"{fn} is in the firmware, whose scripts make no integer of 64 bits")
    if draw:
        # no font of DGX, which a table of fonts by name would bring, and nothing of text, JPEG or curves
        with os.scandir(os.path.join(DGX, "include", "fonts")) as entries:
            fonts = {m for e in entries if e.name.endswith(".h")
                     for m in re.findall(r"^extern const dgx_font_t (\w+);", open(e.path, encoding="utf-8").read(), re.M)}
        brought = sorted(n for n in names if n.startswith(DRAW_NEVER) or n in fonts)
        if brought:
            failed.append("a script of dgx line, dgx size and dgx image size brought: " + ", ".join(brought[:20]))
    else:
        # nothing else of DGX: its functions and data all begin with dgx_, and those of the commands dgx with dgx_tcl_
        others = sorted(n for n in names if (n.startswith("dgx_") and not n.startswith(("dgx_tcl_", "dgx_asset_")))
                        or n.startswith(("dgx_tcl_draw_", "dgx_tcl_vscreen_", "dgx_tcl_image_", "dgx_tcl_charts_")))
        if others:
            failed.append("the firmware holds more of DGX than the interpreter: " + ", ".join(others[:20]))
    failed += lines_failures(build, "draw" if draw else "blink")
    failed += procs_failures(build, "draw" if draw else "blink")
    for line in failed:
        print("check.py: " + line)
    if failed:
        return 1
    what = "the commands dgx line and dgx size, " if draw else ""
    print(f"check.py: ok, {what}{len(kept)} command(s) of the core kept of {len(core)}: {', '.join(sorted(kept))}")
    return 0


if __name__ == "__main__":
    sys.exit(main(sys.argv))
