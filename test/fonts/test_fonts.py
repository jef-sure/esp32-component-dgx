#!/usr/bin/env python3
"""
The fonts of a program by its needs, font2c/dgx_fonts.py, on the host: the needs of this directory built into
dgx_fonts.c and dgx_fonts.h, the letters and the pairs checked, the C compiled as the host tests compile DGX, and the
mistakes a program can make told as they should be.

Run: make -C test/fonts. It needs what a program with needs needs: a C compiler and FreeType for font2c, fontconfig,
and the DejaVu fonts (DejaVu Sans and DejaVu Sans Mono) installed; without them it says so and checks nothing.
"""
import json
import os
import re
import shutil
import struct
import subprocess
import sys
import tempfile

HERE = os.path.dirname(os.path.abspath(__file__))
DGX = os.path.abspath(os.path.join(HERE, "..", ".."))
TOOL = os.path.join(DGX, "font2c", "dgx_fonts.py")
STUBS = os.path.join(DGX, "host", "stubs")
failures = 0


def check(condition, what):
    global failures
    if not condition:
        failures += 1
        print(f"FAIL: {what}")


def tool(*args):
    run = subprocess.run([sys.executable, "-I", TOOL] + list(args), capture_output=True, text=True)
    return run.returncode, run.stdout, run.stderr


def build(work, needs, board=True, rules=True):
    """The tool run on these needs (a text, the words of the file after the component line); exit code, stdout, stderr."""
    head = f"component {DGX}\n"
    if board:
        head += "scale 4\nboard pixels 1280 800\nboard mm 217 136\n"
    if rules:
        head += f"rules {os.path.join(HERE, 'fonts.rules')}\n"
    path = os.path.join(work, "needs.txt")
    with open(path, "w", encoding="utf-8") as f:
        f.write(head + needs)
    return tool("build", path, os.path.join(work, "out"))


def have_dejavu():
    try:
        out = subprocess.run(["fc-list", ":postscriptname=DejaVuSans", "--format", "%{postscriptname}\n"], capture_output=True, text=True).stdout
        mono = subprocess.run(["fc-list", ":postscriptname=DejaVuSansMono", "--format", "%{postscriptname}\n"], capture_output=True, text=True).stdout
    except OSError:
        return False
    return "DejaVuSans" in out.split() and "DejaVuSansMono" in mono.split()


def test_build(work):
    po, keys, title = (os.path.join(HERE, f) for f in ("strings.po", "keys.json", "title.txt"))
    own = os.path.join(DGX, "src", "fonts", "TerminusTTFMedium12.c")  # as a font of the program's own
    code, out, err = build(work, f"""need title
size 4.5mm
text {title}
need text
size 12pt
mono 1
text {po}
need hand
dgx font0ss
text {po}
except {{}}
need time
file {own}
letters 0123456789:
need keys
size 4mm
postscript DejaVuSans
text {keys}
need same
size 4mm
postscript DejaVuSans
text {title}
""")
    check(code == 0, f"build: {err.strip()}")
    if code:
        return
    outdir = os.path.join(work, "out")
    h = open(os.path.join(outdir, "dgx_fonts.h"), encoding="utf-8").read()
    c = open(os.path.join(outdir, "dgx_fonts.c"), encoding="utf-8").read()
    for line in ("extern const dgx_font_t dgx_font_text;", "#define dgx_font_text() DGX_FONT_CALLED(dgx_font_text)", "#define DGX_FONT_TEXT_MADE 1", "#define DGX_FONT_TEXT_PX 48", "#define DGX_FONT_HAND_MADE 0",
                 "#define DGX_FONT_TIME_MADE 0", "#define DGX_FONT_KEYS_MM 4", "#define DGX_FONT_TITLE_MM 4.5", "#define DGX_FONT_TITLE_PX 27",
                 "#define DGX_FONT_NEEDS(X) X(title) X(text) X(hand) X(time) X(keys) X(same)", "#define DGX_FONTS_BOARD_WIDTH_MM 217",
                 "#define DGX_FONTS_SCALE 4"):
        check(line in h, f"header has: {line}")
    # 4 mm at 1280/217 px/mm is 24 px: keys and same share one font of DejaVu Sans at 24 px
    check("#define DGX_FONT_KEYS_PX 24" in h and "#define DGX_FONT_SAME_PX 24" in h, "4 mm is 24 px on this board")
    arrays = re.findall(r"^static const uint8_t (\w+)_bitmaps\[\]", c, re.M)
    check(sorted(arrays) == ["DejaVuSansBook24", "DejaVuSansMonoBook27", "DejaVuSansMonoBook48"], f"three fonts made for six needs: {arrays}")
    check("#define dgx_font_same dgx_font_keys" in h and "const dgx_font_t dgx_font_same" not in c,
          "keys and same share one font, same being another name of keys'")
    check("static const uint8_t bitmaps[]" not in c, "the arrays are named by the font")
    check('#include "fonts/font0ss.h"' in h and "extern const dgx_font_t TerminusTTFMedium12;" in h, "fonts as they are are declared in the header")
    check("#define dgx_font_hand font0ss" in h and "#define dgx_font_time TerminusTTFMedium12" in h, "fonts as they are are macros of their own names")
    check("return font0ss();" not in c, "no adapter of a font as it is in the C: the library of DGX does not refer to the program")
    # the letters of the text need are exactly the letters of its .po, no ASCII thrown in
    code, letters, err = tool("letters", po)
    check(code == 0, f"letters: {err.strip()}")
    code, text, err = tool("json", os.path.join(outdir, "dgx_fonts.c"), "--font", "dgx_font_text")
    check(code == 0, f"json: {err.strip()}")
    if code == 0:
        glyphs = {chr(int(k)) for k in json.loads(text)["glyphs"]}
        check(glyphs == set(letters.strip("\n")), f"the glyphs of text are the letters of strings.po: {''.join(sorted(glyphs ^ set(letters.strip())))}")
        check("щ" in glyphs and "{" in glyphs and "A" not in glyphs, "Cyrillic and the braces of the strings in, no ASCII the strings have not")
    code, text, err = tool("json", os.path.join(outdir, "dgx_fonts.c"), "--font", "dgx_font_same")
    if code == 0:
        glyphs = {chr(int(k)) for k in json.loads(text)["glyphs"]}
        check({"a", "Q", "ё", "Й", "1", ","} <= glyphs, "the strings of the keyboard's JSON, ASCII and Russian, are in its font")
        check("Ä" in glyphs, "the letters of the other need of the pair are in it too")
    # the C compiles as the host tests compile DGX
    run = subprocess.run(["cc", "-std=gnu11", "-Wall", "-Wextra", "-Wno-unused-parameter", "-c", f"-I{STUBS}", f"-I{os.path.join(DGX, 'include')}",
                          "-include", os.path.join(STUBS, "esp_log.h"), os.path.join(outdir, "dgx_fonts.c"), "-o", os.path.join(outdir, "dgx_fonts.o")],
                         capture_output=True, text=True)
    check(run.returncode == 0, f"dgx_fonts.c compiles: {run.stderr.strip()}")
    # the same again: nothing rewritten
    code, out, err = tool("build", os.path.join(work, "needs.txt"), outdir)
    check(code == 0 and "as they were" in out, f"a second run leaves the files: {out.strip()} {err.strip()}")
    check(not os.path.exists(os.path.join(outdir, "work")), "the work of font2c is cleared")


def test_mistakes(work):
    po, keys, title = (os.path.join(HERE, f) for f in ("strings.po", "keys.json", "title.txt"))
    cases = [
        ("a font as it is without the letters", f"need hand\ndgx font0ss\ntext {po}\n", True, True, "lacks the characters"),
        ("a need by family without rules", f"need text\nsize 12pt\nmono 1\ntext {po}\n", True, False, "declared no rules"),
        ("a size in mm without the display", f"need title\nsize 4.5mm\ntext {title}\n", False, True, "needs the display"),
        ("a need named as a function of DGX", f"need string_bounds\nsize 12pt\ntext {title}\n", True, True, "is already a function of DGX"),
        ("an unknown PostScript name", f"need title\nsize 12pt\npostscript NoSuchFace-Regular\ntext {title}\n", True, True, "no installed face has the PostScript name"),
        ("an unknown font of DGX", f"need hand\ndgx NoSuchFont\n", True, True, "DGX has no font"),
        ("no letters at all", "need title\nsize 12pt\n", True, True, "no characters"),
        ("a need twice with different fonts", f"need title /a/CMakeLists.txt\nsize 12pt\ntext {title}\nneed title /b/CMakeLists.txt\nsize 14pt\ntext {title}\n",
         True, True, "declared twice with different fonts: DejaVu Sans Mono Book at 48 px in /a/CMakeLists.txt, DejaVu Sans Mono Book at 56 px in /b/CMakeLists.txt"),
        ("a font as it is with a size", f"need hand\ndgx font0ss\nsize 12pt\ntext {title}\n", True, True, "has its own size"),
        ("an exact face with mono", f"need title\nsize 12pt\npostscript DejaVuSans\nmono 1\ntext {title}\n", True, True, "postscript names the face itself; mono do not apply"),
        ("a font file with a family", f"need title\nsize 12pt\nsource /x.ttf\nfamily DejaVu*\ntext {title}\n", True, True, "source names the face itself; family do not apply"),
    ]
    for what, needs, board, rules, expected in cases:
        shutil.rmtree(os.path.join(work, "out"), ignore_errors=True)
        code, out, err = build(work, needs, board, rules)
        check(code == 1 and expected in err, f"{what}: told '{expected}', got exit {code}: {err.strip()}")


def test_needs_file(work):
    """A needs file written by hand, as a program built on the host keeps it: relative paths, no component line, the
    board and the rules as arguments."""
    rel = os.path.relpath(HERE, work)
    with open(os.path.join(work, "fonts.needs"), "w", encoding="utf-8") as f:
        f.write(f"""# the fonts of the program, for the board and for the host alike
need text
size 12pt
mono 1
text {rel}/strings.po
need keys
size 4mm
postscript DejaVuSans
text {rel}/keys.json
need hand
dgx font0ss
text {rel}/strings.po
except {{}}
""")
    out = os.path.join(work, "out-file")
    code, told, err = tool("build", os.path.join(work, "fonts.needs"), out, "--scale", "4", "--pixels", "1280", "800", "--mm", "217", "136",
                           "--rules", os.path.join(HERE, "fonts.rules"))
    check(code == 0, f"a needs file with the board as arguments: {err.strip()}")
    if code == 0:
        h = open(os.path.join(out, "dgx_fonts.h"), encoding="utf-8").read()
        check("#define DGX_FONT_TEXT_PX 48" in h and "#define DGX_FONT_KEYS_PX 24" in h and "#define DGX_FONTS_SCALE 4" in h,
              "the sizes and the board from the arguments")
        check("#define DGX_FONT_NEEDS(X) X(text) X(keys) X(hand)" in h, "the needs in the order of the file")
    code, told, err = tool("build", os.path.join(work, "fonts.needs"), out, "--pixels", "1280", "800", "--mm", "217", "136",
                           "--rules", os.path.join(HERE, "fonts.rules"))
    check(code == 0 and "#define DGX_FONT_TEXT_PX 12" in open(os.path.join(out, "dgx_fonts.h"), encoding="utf-8").read(),
          f"without a scale a point is a pixel: {err.strip()}")
    with open(os.path.join(work, "twice.needs"), "w", encoding="utf-8") as f:
        f.write("scale 4\nscale 3\nneed text\nsize 12pt\nletters abc\n")
    code, told, err = tool("build", os.path.join(work, "twice.needs"), out)
    check(code == 1 and "scale given twice" in err, f"a word twice with other values is told: {err.strip()}")
    with open(os.path.join(work, "again.needs"), "w", encoding="utf-8") as f:
        f.write("scale 4\nboard pixels 1280 800\nscale 4\nboard pixels 1280 800\nneed text\nsize 12pt\nletters abc\npostscript DejaVuSans\n")
    code, told, err = tool("build", os.path.join(work, "again.needs"), out)
    check(code == 0, f"the same board told again is no mistake: {err.strip()}")


def test_twice(work):
    """A need told in two places that come to one font is one need with the letters of both."""
    po, title = (os.path.join(HERE, f) for f in ("strings.po", "title.txt"))
    code, told, err = build(work, f"need title /a/CMakeLists.txt\nsize 12pt\ntext {title}\nneed title /b/CMakeLists.txt\nsize 12pt\ntext {po}\n"
                                  f"need hand /a/CMakeLists.txt\ndgx font0ss\nletters abc\nneed hand /b/CMakeLists.txt\ndgx font0ss\nletters xyz\n")
    check(code == 0, f"a need told twice with one font: {err.strip()}")
    if code == 0:
        h = open(os.path.join(work, "out", "dgx_fonts.h"), encoding="utf-8").read()
        check(h.count("extern const dgx_font_t dgx_font_title;") == 1 and "#define DGX_FONT_NEEDS(X) X(title) X(hand)" in h, "one need in the header")
        code, text, err = tool("json", os.path.join(work, "out", "dgx_fonts.c"), "--font", "dgx_font_title")
        if code == 0:
            glyphs = {chr(int(k)) for k in json.loads(text)["glyphs"]}
            check("Ä" in glyphs and "щ" in glyphs, "the letters of both places are in the font")


def test_lists(work):
    """A list of fonts for font2c -jo given as it is beside the needs: its functions in the same header, and the same
    list run through font2c alone."""
    with open(os.path.join(work, "own.list"), "w", encoding="utf-8") as f:
        f.write("# the fonts of a component, as it names them\n"
                "-n widgets_title /usr/share/fonts/truetype/dejavu/DejaVuSans.ttf 24 0x20 0x7e 0xc4 0xdc\n"
                "/usr/share/fonts/truetype/dejavu/DejaVuSans.ttf 30 0x30 0x39\n")
    needs = f"need keys\nsize 4mm\npostscript DejaVuSans\ntext {os.path.join(HERE, 'keys.json')}\nlist own.list\n"
    with open(os.path.join(work, "with-list.needs"), "w", encoding="utf-8") as f:
        f.write(needs)
    out = os.path.join(work, "out-list")
    code, told, err = tool("build", os.path.join(work, "with-list.needs"), out, "--pixels", "1280", "800", "--mm", "217", "136")
    check(code == 0, f"a needs file with a list: {err.strip()}")
    if code == 0:
        h = open(os.path.join(out, "dgx_fonts.h"), encoding="utf-8").read()
        c = open(os.path.join(out, "dgx_fonts.c"), encoding="utf-8").read()
        check("#define widgets_title dgx_font_keys" in h and "extern const dgx_font_t dgx_fonts_DejaVuSansBook30;" in h,
              "the fonts of the list are declared")
        check("#define DGX_FONT_NEEDS(X) X(keys)" in h, "the list's fonts are no needs")
        # keys and widgets_title are one face at 24 px: one font, two names
        check(len(re.findall(r"^static const uint8_t DejaVuSansBook24_bitmaps\[\]", c, re.M)) == 1 and "#define widgets_title dgx_font_keys" in h,
              "a font of the list and a need of the same face and size are one font")
        check("widgets_title: from a list" in told, f"the list's fonts are told: {told.strip()}")
    # the list alone through font2c, as a project without the needs may run it
    run = subprocess.run([os.path.join(out, "font2c"), "-jo", os.path.join(work, "own.list"), "-o", os.path.join(work, "alone")],
                         capture_output=True, text=True)
    check(run.returncode == 0 and os.path.exists(os.path.join(work, "alone.h")), f"font2c -jo alone: {run.stderr.strip()}")
    if run.returncode == 0:
        h = open(os.path.join(work, "alone.h"), encoding="utf-8").read()
        check("extern const dgx_font_t widgets_title;" in h and "extern const dgx_font_t alone_DejaVuSansBook30;" in h, "the fonts of the list alone")



def test_file_before_0_12(work):
    """A font of the program made by font2c before DGX 0.12, a function then and not a constant: its need is taken by
    the call of then, dgx_font_<need>(), and the tool says to make the font again."""
    d = os.path.join(work, "before")
    os.makedirs(d, exist_ok=True)
    text = open(os.path.join(DGX, "src", "fonts", "TerminusTTFMedium12.c"), encoding="utf-8").read()
    m = re.search(r"const dgx_font_t (\w+) = \{(.*?)\};", text, re.S)
    names = {"y_advance": "yAdvance", "y_offset_lowest": "yOffsetLowest", "x_widest": "xWidest", "x_width_average": "xWidthAverage",
             "y_bottom_max": "yBottomMax", "x_offset_lowest": "xOffsetLowest", "x_right_max": "xRightMax"}
    body = re.sub(r"\.(\w+) =", lambda f: "." + names.get(f.group(1), f.group(1)) + " =", m.group(2))
    old = text[:m.start()] + f"dgx_font_t* {m.group(1)}() {{\n\tstatic dgx_font_t rval = {{{body}}};\n\treturn &rval;\n}}" + text[m.end():]
    old = old.replace("dgx_glyph_array_t", "glyph_array_t").replace("dgx_glyph_t", "glyph_t")
    path = os.path.join(d, "Old12.c")
    with open(path, "w", encoding="utf-8") as f:
        f.write(old)
    code, out, err = build(d, f"need clock\nfile {path}\nletters 0123456789\n")
    check(code == 0, f"a font of before 0.12 as a file: {err.strip()}")
    if code == 0:
        h = open(os.path.join(d, "out", "dgx_fonts.h"), encoding="utf-8").read()
        check("dgx_font_t *TerminusTTFMedium12(void);" in h and "#define dgx_font_clock() TerminusTTFMedium12()" in h
              and "extern const dgx_font_t TerminusTTFMedium12;" not in h, "a font of before 0.12 is taken by the call of then")
        check("made by font2c before DGX 0.12" in out, f"the tool tells to make it again: {out.strip()}")

def pointer_form(text):
    """A font of DGX as font2c wrote it before DGX 0.12.1: its glyphs point into bitmaps[], its ranges into glyphs[]."""
    text = re.sub(r"\{\s*(\d+)\s*,((?:\s*-?\d+\s*,){4}\s*-?\d+)\s*,\s*0\s*\}", r"{ {.bitmap = bitmaps + \1 },\2 }", text)
    text = re.sub(r"\{(0x[0-9a-f]+\s*,\s*0x[0-9a-f]+\s*,\s*)(\d+)\s*\}", lambda m: m.group(0) if m.group(1).startswith("0x0 ") and m.group(2) == "0"
                  else "{" + m.group(1) + "glyphs + " + m.group(2) + " }", text)
    return re.sub(r",?\n\s*\.glyphs = glyphs,\n\s*\.data = bitmaps,?\n", "\n", text)


def test_file_before_0_12_1(work):
    """A font of the program whose glyphs hold pointers, as font2c wrote them before DGX 0.12.1, is refused with the way
    to rewrite it, and dgx_fonts.py upgrade rewrites it: then it is taken, and it has the glyphs it had."""
    d = os.path.join(work, "pointers")
    os.makedirs(d, exist_ok=True)
    bundled = os.path.join(DGX, "src", "fonts", "TerminusTTFMedium12.c")
    old = pointer_form(open(bundled, encoding="utf-8").read())
    check("{.bitmap = bitmaps + " in old and "glyphs + " in old and ".data =" not in old, "a font of the form before 0.12.1 is made for the test")
    path = os.path.join(d, "Pointers12.c")
    with open(path, "w", encoding="utf-8") as f:
        f.write(old)
    code, out, err = build(d, f"need clock\nfile {path}\nletters 0123456789\n")
    check(code != 0 and f"dgx_fonts.py upgrade {path}" in err, f"a font whose glyphs hold pointers is refused with the way to rewrite it: {err.strip()}")
    code, out, err = tool("upgrade", path)
    check(code == 0 and "rewritten" in out, f"upgrade rewrites it: {err.strip()}")
    code, out, err = tool("upgrade", path)
    check(code == 0 and "already" in out, f"upgrade leaves a font of now as it is: {out.strip()} {err.strip()}")
    code, out, err = build(d, f"need clock\nfile {path}\nletters 0123456789\n")
    check(code == 0, f"the font rewritten is taken: {err.strip()}")
    a, b = tool("json", bundled), tool("json", path)
    check(a[0] == 0 and b[0] == 0 and json.loads(a[1])["glyphs"] == json.loads(b[1])["glyphs"], "the font rewritten has the glyphs it had")


TINY_HW = {"format": "hw-font", "formatVersion": 1, "name": "tiny \"test\"", "baseLine": 139, "xHeight": 58, "symbolSpace": 16, "spaceWidth": 40,
           "symbolOffsetX": 66, "symbolOffsetY": 48, "symbolSizeX": 100, "symbolSizeY": 202, "codePoints": {
               "33": {"mainSegments": [{"type": "line", "points": [{"x": 105, "y": 68}, {"x": 82, "y": 158}], "length": 92.89, "pieces": 1, "pixels": 91},
                                       {"type": "dot", "points": [{"x": 76, "y": 184}], "length": 0, "pieces": 0, "pixels": 1}],
                      "postSegments": [], "beginConnection": [], "endConnection": [], "width": 30, "top": -119, "bottom": -3, "left": 10, "right": 39,
                      "lineLeft": 10, "lineRight": 23, "lineWidth": 14, "upLeft": 24, "upRight": 39, "advance": 42, "spaceBefore": 12},
               "49": {"mainSegments": [{"type": "line", "points": [{"x": 110, "y": 67}, {"x": 110, "y": 187}], "length": 120, "pieces": 1, "pixels": 120}],
                      "postSegments": [], "beginConnection": [], "endConnection": [], "width": 1, "top": -120, "bottom": 0, "left": 44, "right": 44,
                      "lineLeft": 44, "lineRight": 44, "lineWidth": 1, "upLeft": None, "upRight": None, "advance": 17}}}


def file_of_c(work, c_path, name):
    """The file of bytes font2c/font2bin.c writes of a font of C compiled with it, or None."""
    program = os.path.join(work, f"font2bin-{name}")
    run = subprocess.run(["cc", "-std=gnu11", "-w", f"-DFONT={name}", "-I" + os.path.join(DGX, "include"), "-I" + os.path.join(DGX, "host", "stubs"),
                          "-I" + os.path.dirname(c_path), "-include", os.path.join(DGX, "host", "stubs", "esp_log.h"),
                          os.path.join(DGX, "font2c", "font2bin.c"), c_path, "-o", program], capture_output=True, text=True)
    if run.returncode:
        print(run.stderr)
        return None
    out = program + ".dgxf"
    return open(out, "rb").read() if subprocess.run([program, out]).returncode == 0 else None


def same_but_about(a, b):
    """Two files of a font the same byte for byte but for the text about the font, which is last, and its place."""
    if a is None or b is None or a[:4] != b"DGXF" or b[:4] != b"DGXF":
        return False
    end = lambda x: struct.unpack_from("<I", x, 52)[0] or len(x)
    tables = min(end(a), end(b))
    mask = lambda x: x[:28] + b"\0" * 4 + x[32:52] + b"\0" * 8 + x[60:tables]
    return mask(a) == mask(b) and abs(end(a) - end(b)) < 4


def about_of(data):
    at, n = struct.unpack_from("<II", data, 52)
    return data[at:at + n].decode("utf-8") if at else ""


def letters_of_dgxf(path):
    """The characters a file of a font has, by the ranges of its header."""
    if not os.path.exists(path):
        return None
    data = open(path, "rb").read()
    count, = struct.unpack_from("<H", data, 22)
    ranges, = struct.unpack_from("<I", data, 32)
    out = set()
    for i in range(count):
        first, number, _ = struct.unpack_from("<III", data, ranges + 12 * i)
        out |= {chr(c) for c in range(first, first + number)}
    return out


def test_romfs(work):
    """A need with romfs <partition> is written as a file of bytes into pack/ and listed for the pack of the
    partition; the firmware has neither its function nor its glyphs."""
    d = os.path.join(work, "romfs")
    os.makedirs(d, exist_ok=True)
    outdir = os.path.join(d, "out")
    pack = os.path.join(outdir, "pack")
    read = lambda name: open(os.path.join(outdir, name), encoding="utf-8").read()
    listed = lambda: read("dgx_fonts-files.txt").splitlines() if os.path.exists(os.path.join(outdir, "dgx_fonts-files.txt")) else None
    packed_files = lambda: sorted(os.listdir(pack)) if os.path.isdir(pack) else []
    face = "size 14px\npostscript DejaVuSans\n"

    def compiles():
        run = subprocess.run(["cc", "-std=gnu11", "-Wall", "-Wextra", "-Wno-unused-parameter", "-c", f"-I{STUBS}", f"-I{os.path.join(DGX, 'include')}",
                              "-include", os.path.join(STUBS, "esp_log.h"), os.path.join(outdir, "dgx_fonts.c"), "-o", os.path.join(outdir, "dgx_fonts.o")],
                             capture_output=True, text=True)
        check(run.returncode == 0, f"dgx_fonts.c compiles: {run.stderr.strip()}")

    two = f"need a\n{face}letters ABC\nneed b\n{face}letters xyz\nromfs res\n"
    code, out, err = build(d, two)
    check(code == 0, f"a need in the pack: {err.strip()}")
    if code:
        return
    h, c = read("dgx_fonts.h"), read("dgx_fonts.c")
    check("dgx_font_a;" in h and "dgx_font_b" not in h and "dgx_font_b" not in c, "the packed need has no dgx_font_b")
    check(glyphs_of(os.path.join(outdir, "dgx_fonts.c"), "dgx_font_a") == set("ABC"), "the firmware's font has only the letters of its need")
    check("#define DGX_FONT_B_PX 14\n" in h and "#define DGX_FONT_B_MADE 1\n" in h, "the macros of a packed need stay")
    check(any(l.startswith("/* b:") and "in the pack of the partition res" in l for l in h.splitlines()), "the comment names the partition")
    check("#define DGX_FONT_NEEDS(X) X(a)\n" in h, "DGX_FONT_NEEDS names the fonts of the firmware")
    check(listed() == ["dgx_font_b pack/b.dgxf res"], f"the list of the packed font: {listed()}")
    check(letters_of_dgxf(os.path.join(pack, "b.dgxf")) == set("xyz"), f"the file of b has its letters: {letters_of_dgxf(os.path.join(pack, 'b.dgxf'))}")
    check(not [f for f in os.listdir(outdir) if f.endswith(".dgxf")], "no file of a font beside dgx_fonts.c without files")
    used = read("fonts-used.txt")
    check("b at 14 px" in used and re.search(r"used by: b at 14 px.*in the pack of the partition res", used)
          and not re.search(r"used by: a at .*partition", used), f"fonts-used.txt names the partition: {used}")
    stamp = os.stat(os.path.join(pack, "b.dgxf")).st_mtime_ns
    code, out, err = build(d, two)
    check(code == 0 and "as they were" in out and os.stat(os.path.join(pack, "b.dgxf")).st_mtime_ns == stamp, f"nothing rewritten: {err.strip()}")

    # one font within one place, with the letters of all its needs; another partition, another font
    needs = (f"need a\n{face}letters ABC\nneed b\n{face}letters xy\nromfs res\nneed c\n{face}letters z\nromfs res\n"
             f"need d\n{face}letters 12\nromfs other\n")
    code, out, err = build(d, needs)
    check(code == 0, f"packed needs of one face: {err.strip()}")
    if code == 0:
        have = [letters_of_dgxf(os.path.join(pack, f"{n}.dgxf")) for n in "bcd"]
        check(have == [set("xyz"), set("xyz"), set("12")], f"one font within a partition: {have}")
        check(listed() == ["dgx_font_b pack/b.dgxf res", "dgx_font_c pack/c.dgxf res", "dgx_font_d pack/d.dgxf other"], f"the list: {listed()}")
        check(glyphs_of(os.path.join(outdir, "dgx_fonts.c"), "dgx_font_a") == set("ABC"), "the firmware's font takes none of them")

    # one name in one place is one need
    code, out, err = build(d, f"need b\n{face}letters x\nromfs res\nneed b\n{face}letters y\nromfs res\n")
    check(code == 0 and letters_of_dgxf(os.path.join(pack, "b.dgxf")) == set("xy") and packed_files() == ["b.dgxf"],
          f"two declarations of one place are one need, the files of before gone: {err.strip()} {packed_files()}")
    check("const dgx_font_t" not in read("dgx_fonts.c"), "needs only in the pack: no font in dgx_fonts.c")
    compiles()

    # every kind of need: a font of DGX, one of C of the program, a handwritten one
    mine = re.sub(r"\bTerminusTTFMedium12\b", "Mine12", open(os.path.join(DGX, "src", "fonts", "TerminusTTFMedium12.c"), encoding="utf-8").read())
    mine_c = os.path.join(d, "Mine12.c")
    with open(mine_c, "w", encoding="utf-8") as f:
        f.write(mine)
    with open(os.path.join(d, "tiny.json"), "w", encoding="utf-8") as f:
        json.dump(TINY_HW, f)
    kinds = (f"need hand\ndgx font0ss\nletters abc\nromfs res\nneed mine\nfile {mine_c}\nletters 0123\nromfs res\n"
             f"need pen\nsource {os.path.join(d, 'tiny.json')}\nromfs res\n")
    code, out, err = build(d, kinds)
    check(code == 0, f"the other kinds in the pack: {err.strip()}")
    if code == 0:
        h = read("dgx_fonts.h")
        check("fonts/font0ss.h" not in h and "dgx_font_hand" not in h and "#define dgx_font" not in h and "extern const" not in h
              and "dgx_hw_font.h" not in h, f"the header pulls no packed font into the firmware: {h}")
        check("#define DGX_FONT_HAND_MADE 0\n" in h and "#define DGX_FONT_PEN_MADE 0\n" in h, "MADE of the packed fonts as they are")
        check(packed_files() == ["hand.dgxf", "mine.dgxf", "pen.dgxf"], f"the files of the pack: {packed_files()}")
        check("license: " in about_of(open(os.path.join(pack, "hand.dgxf"), "rb").read()), "a font of DGX in the pack tells its license")
        check("0" in (letters_of_dgxf(os.path.join(pack, "mine.dgxf")) or ()), "the font of C of the program is written")
        compiles()

    # with files: the packed fonts are not embedded again
    code, out, err = build(d, "files\n" + kinds + f"need a\n{face}letters ABC\nneed e\n{face}letters q\nromfs res\n")
    check(code == 0, f"packed needs with files: {err.strip()}")
    if code == 0:
        lines = listed() or []
        for n in ("hand", "mine", "pen", "e"):
            of = [l for l in lines if l.split()[0] == f"dgx_font_{n}"]
            check(of == [f"dgx_font_{n} pack/{n}.dgxf res"], f"one line of {n}, of the pack: {of}")
        check(not any(l.split()[0] == "Mine12" for l in lines) and not os.path.exists(os.path.join(outdir, "Mine12.dgxf")),
              "a font of C only in the pack is not among the embedded files")
        check("font0ss font0ss.dgxf" in lines and any(l.startswith("dgx_font_a dgx_font_a") for l in lines),
              f"every font of DGX and the firmware's are there as before: {lines}")
        check(not any("dgx_font_e" in l and "pack/" not in l for l in lines), "a packed font made is not embedded")

    # taken back, the file and the line go
    code, out, err = build(d, f"files\nneed e\n{face}letters q\n")
    check(code == 0 and packed_files() == [] and not any("pack/" in l for l in listed() or ["pack/"]), f"taken back with files: {err.strip()} {packed_files()}")
    build(d, two)
    code, out, err = build(d, f"need b\n{face}letters xyz\n")
    check(code == 0 and packed_files() == [] and listed() is None and "dgx_font_b" in read("dgx_fonts.h"), f"taken back: {err.strip()} {packed_files()}")

    # mistakes
    old = os.path.join(d, "Old.c")
    with open(old, "w", encoding="utf-8") as f:
        f.write(re.sub(r"const dgx_font_t Mine12 = \{(.*?)\n?\};", r"dgx_font_t *Mine12(void) { static dgx_font_t f = {\1}; return &f; }", mine, flags=re.S))
    cases = [
        ("two places", f"need b /a/CMakeLists.txt\n{face}letters x\nneed b /b/CMakeLists.txt\n{face}letters y\nromfs res\n",
         "the need b is declared twice with different places: in the firmware in /a/CMakeLists.txt, in the pack of the partition res in /b/CMakeLists.txt"),
        ("two partitions", f"need b /a/CMakeLists.txt\n{face}letters x\nromfs one\nneed b /b/CMakeLists.txt\n{face}letters x\nromfs res\n",
         "in the pack of the partition one in /a/CMakeLists.txt, in the pack of the partition res in /b/CMakeLists.txt"),
        ("romfs twice", f"need b\n{face}letters x\nromfs res\nromfs res\n", "romfs given twice for the need b"),
        ("romfs without a label", f"need b\n{face}letters x\nromfs\n", "romfs without a label"),
        ("a label that is none", f"need b\n{face}letters x\nromfs a b\n", "romfs 'a b': a label"),
        ("a font that is a function", f"need old\nfile {old}\nletters 0\nromfs res\n", "the need old goes into the pack of the partition res"),
        ("a list's font of the name of a packed need", f"need b\n{face}letters x\nromfs res\nlist {os.path.join(d, 'b.list')}\n",
         "dgx_font_b"),
    ]
    with open(os.path.join(d, "b.list"), "w", encoding="utf-8") as f:
        f.write(f"-n dgx_font_b {dejavu_file()} 12 0x41 0x5a\n")
    for what, needs, expected in cases:
        code, out, err = build(d, needs)
        check(code == 1 and expected in err, f"{what}: told '{expected}', got exit {code}: {err.strip()}")
    with open(os.path.join(d, "deny.rules"), "w", encoding="utf-8") as f:
        f.write('deny "DejaVu*"\n')
    code, out, err = build(d, f"rules {os.path.join(d, 'deny.rules')}\nneed b\n{face}letters x\nromfs res\n", rules=False)
    check(code == 1 and "DejaVu" in err and "deny" in err, f"a deny holds for a packed font: {err.strip()}")


def test_away_from_a_build(work):
    """The options for packs made away from the build of a firmware: --romfs, the pack of the needs that name none,
    --font2c, a font2c that is there already, and the fonts of DGX taken as files that are there already."""
    d = os.path.join(work, "away")
    os.makedirs(d, exist_ok=True)
    face = "size 14px\npostscript DejaVuSans\n"

    def made(name, needs, *options, component=DGX, env=None):
        """The needs built into d/name: exit code, stderr, {file of pack/: bytes}, the lines of dgx_fonts-files.txt."""
        path, out = os.path.join(d, name + ".needs"), os.path.join(d, name)
        with open(path, "w", encoding="utf-8") as f:
            f.write(needs)
        run = subprocess.run([sys.executable, "-I", TOOL, "build", path, out, "--component", component, *options], capture_output=True, text=True,
                             env=dict(os.environ, **env) if env else None)
        pack, index = os.path.join(out, "pack"), os.path.join(out, "dgx_fonts-files.txt")
        files = {f: open(os.path.join(pack, f), "rb").read() for f in os.listdir(pack)} if os.path.isdir(pack) else {}
        return run.returncode, run.stderr, files, open(index, encoding="utf-8").read().splitlines() if os.path.exists(index) else []

    # --romfs: a need without romfs as one with it, and one that names a partition keeps it
    said = made("said", f"need a\n{face}letters ABC\nromfs res\nneed b\n{face}letters xyz\nromfs other\n")
    given = made("given", f"need a\n{face}letters ABC\nneed b\n{face}letters xyz\nromfs other\n", "--romfs", "res")
    check(said[0] == 0 and sorted(said[2]) == ["a.dgxf", "b.dgxf"], f"needs with romfs: {said[1].strip()}")
    check(given == said, f"--romfs res is romfs res of the needs that name no partition: {given[1].strip()} {given[3]}")
    check(given[3] == ["dgx_font_a pack/a.dgxf res", "dgx_font_b pack/b.dgxf other"], f"the list with --romfs: {given[3]}")
    code, err, _, _ = made("label", f"need a\n{face}letters ABC\n", "--romfs", "a b")
    check(code == 1 and "romfs 'a b': a label" in err, f"--romfs with a label that is none: {err.strip()}")
    with open(os.path.join(d, "x.list"), "w", encoding="utf-8") as f:
        f.write(f"-n of_a_list {dejavu_file()} 12 0x41 0x5a\n")
    code, err, _, _ = made("listed", f"need a\n{face}letters ABC\nlist x.list\n", "--romfs", "res")
    check(code == 1 and "x.list" in err and "only of needs" in err, f"--romfs with a list, whose fonts go into a firmware: {err.strip()}")

    # --font2c: that program is run, and none is built
    ready, ran = os.path.join(d, "ready"), os.path.join(d, "ran.txt")
    with open(ready, "w", encoding="utf-8") as f:
        f.write(f"#!/bin/sh\necho ran >>'{ran}'\nexec '{os.path.join(d, 'said', 'font2c')}' \"$@\"\n")
    os.chmod(ready, 0o755)
    used = made("ready_font2c", f"need a\n{face}letters ABC\nromfs res\nneed b\n{face}letters xyz\nromfs other\n", "--font2c", ready,
                env={"CC": "false"})
    check(used == said and os.path.exists(ran), f"--font2c is the font2c that runs: {used[1].strip()}")
    check(not os.path.exists(os.path.join(d, "ready_font2c", "font2c")), "with --font2c none is built")

    # a static font2c takes nothing of the system it runs on: FreeType 2.14 loads libharfbuzz.so.0 when there is one,
    # and a library made for another C library stops the program. This one stops any program that loads it
    alone, trap = os.path.join(d, "static"), os.path.join(d, "trap")
    os.makedirs(alone, exist_ok=True)
    os.makedirs(trap, exist_ok=True)
    subprocess.run([sys.executable, "-c", "import sys; sys.path.insert(0, sys.argv[1]); import dgx_fonts; dgx_fonts.font2c_binary(sys.argv[2], sys.argv[3], static=True)",
                    os.path.dirname(TOOL), DGX, alone], check=True)
    sys.path.insert(0, os.path.join(DGX, "tools"))
    from dgx_kit import needs_libraries
    if needs_libraries(os.path.join(alone, "font2c")):
        print("test_fonts.py: no static libraries of FreeType and C: the static font2c is not tried")
    else:
        with open(os.path.join(trap, "trap.c"), "w", encoding="utf-8") as f:
            f.write("#include <unistd.h>\n__attribute__((constructor)) static void loaded(void) { _exit(99); }\n")
        subprocess.run(["cc", "-shared", "-fPIC", os.path.join(trap, "trap.c"), "-o", os.path.join(trap, "libharfbuzz.so.0")], check=True)
        used = made("static_font2c", f"need a\n{face}letters ABC\nromfs res\nneed b\n{face}letters xyz\nromfs other\n", "--font2c",
                    os.path.join(alone, "font2c"), env={"LD_LIBRARY_PATH": trap})
        check(used == said, f"a static font2c loads no library of the system: {used[1].strip()}")

    # a font2c that stops without a word: its exit code is told
    with open(ready, "w", encoding="utf-8") as f:
        f.write("#!/bin/sh\nexit 7\n")
    code, err, _, _ = made("silent", f"need a\n{face}letters ABC\nromfs res\n", "--font2c", ready)
    check(code == 1 and "font2c failed: exit code 7" in err, f"a font2c that says nothing: {err.strip()}")

    # a font of DGX as a file beside its .c is taken as it is, and nothing is compiled
    kit = os.path.join(d, "dgx")
    os.makedirs(os.path.join(kit, "src", "fonts"))
    shutil.copy(os.path.join(DGX, "src", "fonts", "README.md"), os.path.join(kit, "src", "fonts"))
    shutil.copy(os.path.join(DGX, "src", "fonts", "GLCD5x7.c"), os.path.join(kit, "src", "fonts"))
    own = "need m\ndgx GLCD5x7\nletters abc\nromfs res\n"
    compiled = made("compiled", own)
    check(compiled[0] == 0 and "m.dgxf" in compiled[2], f"a font of DGX compiled: {compiled[1].strip()}")
    code, err, files, _ = made("without", own, component=kit, env={"CC": "false"})
    check(code == 1 and not files, "without the file and a compiler a font of DGX is not made")
    if compiled[0] == 0:
        with open(os.path.join(kit, "src", "fonts", "GLCD5x7.dgxf"), "wb") as f:
            f.write(compiled[2]["m.dgxf"])
        there = made("there", own, component=kit, env={"CC": "false"})
        check(there == compiled, f"the file of a font of DGX that is there is taken: {there[1].strip()}")
        code, err, _, _ = made("letters", own.replace("abc", "abc\u0416"), component=kit, env={"CC": "false"})
        check(code == 1 and "m" in err, f"its letters are checked as before: {err.strip()}")


def test_bin(work):
    """font2c -bin writes a font also as a file of bytes, from the numbers and bytes of its C: the same file but the text
    about the font as font2bin.c writes of the C compiled, for fonts of 1, 2 and 4 bits a pixel and a handwritten one;
    with -jo every font of the lists, by its first name. A files line in the needs gives every font of the program as a
    file beside dgx_fonts.c, those of DGX and of C of the program too, and dgx_fonts-files.txt names the file of every
    name; without it the files go."""
    d = os.path.join(work, "bin")
    os.makedirs(d, exist_ok=True)
    font2c = os.path.join(work, "out", "font2c")
    sans = dejavu_file()
    with open(os.path.join(d, "tiny.json"), "w", encoding="utf-8") as f:
        json.dump(TINY_HW, f)
    for args, name in ((["-n", "One", sans, "14", "0x20", "0x7e", "0x410", "0x44f"], "One"), (["-b", "2", "-n", "Two", sans, "12", "0x20", "0x7e"], "Two"),
                       (["-b", "4", "-n", "Four", sans, "16", "0x20", "0x7e"], "Four"), (["-n", "Hand", "tiny.json"], "Hand")):
        run = subprocess.run([font2c, "-bin", "."] + args, capture_output=True, text=True, cwd=d)
        made = os.path.join(d, name + ".dgxf")
        check(run.returncode == 0 and os.path.exists(made), f"font2c -bin {name}: {run.stderr.strip()}")
        if not os.path.exists(made):
            continue
        data = open(made, "rb").read()
        check(same_but_about(data, file_of_c(d, os.path.join(d, name + ".c"), name)), f"{name}: the file of font2c is that of its C compiled")
        about = about_of(data)
        check(f"name: {name}\n" in about and "made-by: font2c of DGX\n" in about, f"{name}: the text about the font names it: {about[:200]!r}")
        if name != "Hand":
            check("family: DejaVu Sans\n" in about and "copyright: " in about, f"{name}: its family and copyright are told: {about[:300]!r}")
        else:
            check('family: tiny "test"\n' in about, f"the handwritten font's name is told: {about!r}")
    with open(os.path.join(d, "two.list"), "w", encoding="utf-8") as f:
        f.write(f"-n first -n second {sans} 13 0x41 0x5a\n-n hand tiny.json\n")
    run = subprocess.run([font2c, "-jo", "two.list", "-o", "listed", "-bin", "files"], capture_output=True, text=True, cwd=d)
    check(run.returncode != 0, "-bin into a directory that is not there fails")
    os.makedirs(os.path.join(d, "files"))
    run = subprocess.run([font2c, "-jo", "two.list", "-o", "listed", "-bin", "files"], capture_output=True, text=True, cwd=d)
    check(run.returncode == 0 and sorted(os.listdir(os.path.join(d, "files"))) == ["first.dgxf", "hand.dgxf"],
          f"-jo -bin: a file of every font of the lists, by its first name: {run.stderr.strip()} {os.listdir(os.path.join(d, 'files'))}")

    # a build that asks for the files
    mine = re.sub(r"\bTerminusTTFMedium12\b", "Mine12", open(os.path.join(DGX, "src", "fonts", "TerminusTTFMedium12.c"), encoding="utf-8").read())
    with open(os.path.join(d, "Mine12.c"), "w", encoding="utf-8") as f:
        f.write(mine)
    needs = (f"files\nneed text\nsize 14px\npostscript DejaVuSans\nletters ABC\nneed copy\nsize 14px\npostscript DejaVuSans\nletters CDE\n"
             f"need hand\ndgx font0ss\nletters abc\nneed mine\nfile {os.path.join(d, 'Mine12.c')}\nletters 0123\n")
    code, out, err = build(d, needs)
    check(code == 0, f"a build with files: {err.strip()}")
    outdir = os.path.join(d, "out")
    if code == 0:
        index = dict(line.split(" ", 1) for line in open(os.path.join(outdir, "dgx_fonts-files.txt"), encoding="utf-8").read().splitlines())
        files = sorted(f for f in os.listdir(outdir) if f.endswith(".dgxf"))
        dgx_fonts = sorted(os.path.splitext(f)[0] + ".dgxf" for f in os.listdir(os.path.join(DGX, "src", "fonts")) if f.endswith(".c"))
        check(set(dgx_fonts) <= set(files) and "Mine12.dgxf" in files, f"every font of DGX and the program's font of C as a file: {files}")
        check(index.get("dgx_font_hand") == "font0ss.dgxf" and index.get("font0ss") == "font0ss.dgxf" and index.get("dgx_font_mine") == "Mine12.dgxf"
              and index.get("Mine12") == "Mine12.dgxf", f"the index names the file of every name: {index}")
        made = index.get("dgx_font_text")
        check(made and index.get("dgx_font_copy") == made and made in files, f"a font made for two needs is one file, of both names: {index}")
        check(all(v in files for v in index.values()), "every file the index names is there")
        if made:
            name = os.path.splitext(made)[0]
            check(same_but_about(open(os.path.join(outdir, made), "rb").read(), file_of_c(d, os.path.join(outdir, "dgx_fonts.c"), name)),
                  "the file of a font made for the needs is that of dgx_fonts.c compiled")
        check(open(os.path.join(outdir, "Mine12.dgxf"), "rb").read()[:4] == b"DGXF", "the program's font of C is written as a file")
        check(same_but_about(open(os.path.join(outdir, "TerminusTTFMedium12.dgxf"), "rb").read(), open(os.path.join(outdir, "Mine12.dgxf"), "rb").read()),
              "the same font of C gives the same file")
        check("license: " in about_of(open(os.path.join(outdir, "TerminusTTFMedium12.dgxf"), "rb").read()), "a font of DGX tells its license")
        # the font of C changed, dgx_fonts.c not: its file is written again, and the index the rule that embeds the
        # files waits for is newer, though it says the same; a build that changes nothing leaves both as they were
        files_index, fonts_c = os.path.join(outdir, "dgx_fonts-files.txt"), os.path.join(outdir, "dgx_fonts.c")
        os.utime(files_index, (1, 1)), os.utime(fonts_c, (1, 1))
        said = open(files_index, encoding="utf-8").read()
        code, out, err = build(d, needs)
        check(code == 0 and os.stat(files_index).st_mtime == 1 and os.stat(fonts_c).st_mtime == 1, f"a build of no change: {err.strip()}")
        with open(os.path.join(d, "Mine12.c"), "w", encoding="utf-8") as f:
            f.write(mine.replace("0x00, 0x00, 0x20, 0x20, 0x20, 0x20, 0x20, 0x00, 0x20, 0x20", "0x00, 0x00, 0x20, 0x20, 0x20, 0x20, 0x20, 0x20, 0x20, 0x20", 1))  # "!" without its gap, a glyph the need does not take
        code, out, err = build(d, needs)
        check(code == 0 and os.stat(fonts_c).st_mtime == 1 and os.stat(files_index).st_mtime > 1 and open(files_index, encoding="utf-8").read() == said,
              f"a font of C changed: its file and the index written again, dgx_fonts.c not: {err.strip()}")
    code, out, err = build(d, needs.replace("files\n", ""))
    check(code == 0 and not [f for f in os.listdir(outdir) if f.endswith(".dgxf") or f == "dgx_fonts-files.txt"],
          f"without files the files of before go: {err.strip()}")


def test_scale_rules(work):
    """The scale of the frame by a rule on the display of the board: fit, the largest whole scale at which a frame fits,
    fit ... fraction, the largest one in sixteenths, mm, the whole one at which a point is about so many millimetres; 1
    without a display, told; a need of 12 pt made at 12 x the scale; the scale in sixteenths in the header when it is a
    whole number of them; two different scales, and a board of 0 x 0 mm, refused; --scale wins over the file."""
    d = os.path.join(work, "scale")
    os.makedirs(d, exist_ok=True)

    def run(board, scale, *args):
        path = os.path.join(d, "needs.txt")
        with open(path, "w", encoding="utf-8") as f:
            f.write(f"component {DGX}\n{board}{scale}need text\nsize 12pt\npostscript DejaVuSans\nletters AB\n")
        code, out, err = tool("build", path, os.path.join(d, "out"), *args)
        h = open(os.path.join(d, "out", "dgx_fonts.h"), encoding="utf-8").read() if code == 0 else ""
        m = re.search(r"#define DGX_FONTS_SCALE (\S+)", h)
        px = re.search(r"#define DGX_FONT_TEXT_PX (\d+)", h)
        return code, out, err, (float(m.group(1)) if m else None), (int(px.group(1)) if px else None)

    for pixels, mm, want in (("320 240", "58 43", 1), ("800 480", "154 86", 2), ("1024 600", "154 86", 3), ("1280 800", "217 136", 4)):
        code, out, err, scale, px = run(f"board pixels {pixels}\nboard mm {mm}\n", "scale fit 320 200\n")
        check(code == 0 and scale == want and px == 12 * want and f": {want}" in out,
              f"scale fit 320 200 on {pixels}: {want}, 12 pt is {12 * want} px: {scale} {px} {err.strip()} {out.strip()[:200]}")
    code, out, err, scale, _ = run("board pixels 128 64\n", "scale fit 320 200\n")
    check(code == 0 and scale == 1 and "does not fit" in out, f"a frame larger than the display: 1, told: {scale} {out.strip()[:300]}")
    code, out, err, scale, _ = run("", "scale fit 320 200\n")
    check(code == 0 and scale == 1 and "no display declared, 1" in out, f"no display: 1, told: {scale} {err.strip()} {out.strip()[:300]}")
    header = lambda: open(os.path.join(d, "out", "dgx_fonts.h"), encoding="utf-8").read()
    for pixels, sixteenths, want in (("320 240", 16, 12), ("480 320", 21, 16), ("320 480", 16, 12), ("800 480", 32, 24), ("1024 600", 40, 30)):
        code, out, err, scale, px = run(f"board pixels {pixels}\n", "scale fit 320 240 fraction\n")
        check(code == 0 and scale == sixteenths / 16 and px == want and f"#define DGX_FONTS_SCALE16 {sixteenths} " in header()
              and f"in sixteenths: {sixteenths}/16, {sixteenths / 16:g}" in out,
              f"scale fit 320 240 fraction on {pixels}: {sixteenths}/16, 12 pt is {want} px: {scale} {px} {err.strip()} {out.strip()[:200]}")
    code, out, err, scale, _ = run("board pixels 128 64\n", "scale fit 320 240 fraction\n")
    check(code == 0 and scale == 1 and "does not fit" in out and "#define DGX_FONTS_SCALE16 16 " in header(),
          f"a frame larger than the display, in sixteenths: 1, told: {scale} {out.strip()[:300]}")
    code, out, err, scale, _ = run("", "scale fit 320 240 fraction\n")
    check(code == 0 and scale == 1 and "no display declared, 1" in out, f"no display, in sixteenths: 1, told: {scale} {err.strip()} {out.strip()[:300]}")
    for told, sixteenths in (("4", 64), ("1.3125", 21), ("1.3", None)):
        code, out, err, scale, _ = run("", f"scale {told}\n")
        check(code == 0 and scale == float(told) and (f"#define DGX_FONTS_SCALE16 {sixteenths} " in header() if sixteenths else "DGX_FONTS_SCALE16" not in header()),
              f"scale {told}: the sixteenths in the header only when whole: {err.strip()}")
    code, out, err, scale, _ = run("board pixels 480 320\n", "scale fit 320 240\nscale fit 320 240 fraction\n")
    check(code != 0 and "scale given twice: fit 320 240 and fit 320 240 fraction" in err, f"the whole rule and the one in sixteenths are two scales: {err.strip()}")
    code, out, err, scale, _ = run("board pixels 480 320\n", "scale 2\n", "--scale", "fit", "320", "240", "fraction")
    check(code == 0 and scale == 1.3125 and "in sixteenths: 21/16" in out, f"--scale fit ... fraction wins over the file: {scale} {err.strip()}")
    code, out, err, scale, _ = run("", "scale fit 320 240 half\n")
    check(code != 0 and "scale fit <w> <h> fraction" in err, f"a word other than fraction after the frame is refused with the forms: {err.strip()}")
    for pixels, mm, want in (("320 240", "58 43", 2), ("1024 600", "154 86", 3)):
        code, out, err, scale, _ = run(f"board pixels {pixels}\nboard mm {mm}\n", "scale mm 0.4\n")
        check(code == 0 and scale == want, f"scale mm 0.4 on {pixels} of {mm} mm: {want}: {scale} {err.strip()}")
    code, out, err, scale, _ = run("board pixels 1024 600\n", "scale mm 0.4\n")
    check(code == 0 and scale == 1 and "no size in millimetres" in out, f"scale mm without the size: 1, told: {scale} {out.strip()[:300]}")
    code, out, err, scale, _ = run("board pixels 1280 800\nboard mm 217 136\n", "scale fit 320 200\nscale 4\n")
    check(code != 0 and "scale given twice: fit 320 200 and 4" in err, f"two different scales refused: {err.strip()}")
    code, out, err, scale, _ = run("board pixels 1280 800\nboard mm 217 136\n", "scale fit 320 200\nscale fit 320 200\n")
    check(code == 0 and scale == 4, f"the same scale twice is taken: {err.strip()}")
    code, out, err, scale, _ = run("board pixels 1280 800\nboard mm 217 136\n", "scale 2\n", "--scale", "fit", "640", "400")
    check(code == 0 and scale == 2 and "fit 640x400" in out, f"--scale fit wins over the file: {scale} {err.strip()}")
    code, out, err, scale, _ = run("board pixels 1280 800\nboard mm 0 0\n", "scale fit 320 200\n")
    check(code != 0 and "not known" in err, f"a board of 0 x 0 mm stops the build, saying why: {err.strip()}")
    code, out, err, scale, _ = run("", "scale fit 320\n")
    check(code != 0 and "scale fit <w> <h>" in err, f"a rule of the wrong form is refused with the forms: {err.strip()}")


def bdf_font(path, px):
    """A bitmap font of BDF, of its one size px: the letters A and B, frames of 10 x px pixels."""
    rows = "".join("FFC0\n" if y in (0, px - 1) else "8040\n" for y in range(px))
    chars = "".join(f"STARTCHAR {c}\nENCODING {ord(c)}\nSWIDTH 500 0\nDWIDTH 11 0\nBBX 10 {px} 0 -4\nBITMAP\n{rows}ENDCHAR\n" for c in "AB")
    with open(path, "w", encoding="ascii") as f:
        f.write(f"STARTFONT 2.1\nFONT -test-Testbdf-Medium-R-Normal--{px}-{px * 10}-75-75-C-100-ISO10646-1\nSIZE {px} 75 75\n"
                f"FONTBOUNDINGBOX 10 {px} 0 -4\nSTARTPROPERTIES 7\nFAMILY_NAME \"Testbdf\"\nPIXEL_SIZE {px}\nFONT_ASCENT {px - 4}\n"
                f"FONT_DESCENT 4\nCHARSET_REGISTRY \"ISO10646\"\nCHARSET_ENCODING \"1\"\nCOPYRIGHT \"Copyright (c) 2026 the test\"\n"
                f"ENDPROPERTIES\nCHARS 2\n{chars}ENDFONT\n")


def test_bitmap_font_in_a_list(work):
    """A list may name any font file font2c reads, a bitmap font of BDF at its own size too, with what it says of its
    copyright in fonts-used.txt; at a size it has not, font2c says which it has."""
    bdf_font(os.path.join(work, "test20.bdf"), 20)
    with open(os.path.join(work, "bdf.list"), "w", encoding="utf-8") as f:
        f.write("-n bitmap_font test20.bdf 20 0x41 0x42\n")
    with open(os.path.join(work, "bdf.needs"), "w", encoding="utf-8") as f:
        f.write(f"component {DGX}\nlist bdf.list\n")
    out = os.path.join(work, "out-bdf")
    code, told, err = tool("build", os.path.join(work, "bdf.needs"), out)
    check(code == 0, f"a BDF in a list: {err.strip()}")
    if code == 0:
        h = open(os.path.join(out, "dgx_fonts.h"), encoding="utf-8").read()
        used = open(os.path.join(out, "fonts-used.txt"), encoding="utf-8").read()
        check("extern const dgx_font_t bitmap_font;" in h and glyphs_of(os.path.join(out, "dgx_fonts.c"), "bitmap_font") == {"A", "B"},
              "the function of the BDF is declared and has its two letters")
        check("copyright: Copyright (c) 2026 the test" in used, f"fonts-used.txt has the COPYRIGHT of the BDF: {used}")
    # a size the bitmaps have not: font2c names the sizes they have, where it made the font of their own size under the
    # name of the size asked for
    with open(os.path.join(work, "bdf.list"), "w", encoding="utf-8") as f:
        f.write("-n bitmap_font test20.bdf 12 0x41 0x42\n")
    code, told, err = tool("build", os.path.join(work, "bdf.needs"), out)
    check(code == 1 and "a font of bitmaps, with no 12 px; its size: 20 px" in err, f"a BDF at a size it has not: exit {code}, {err.strip()}")
    alone = os.path.join(work, "bdf-alone")
    os.makedirs(alone, exist_ok=True)
    run = subprocess.run([os.path.join(out, "font2c"), os.path.join(work, "test20.bdf"), "12", "0x41", "0x42"], capture_output=True, text=True,
                         cwd=alone)
    check(run.returncode == 1 and "its size: 20 px" in run.stderr and not os.listdir(alone),
          f"font2c alone, a BDF at a size it has not: exit {run.returncode}, {run.stderr.strip()}, files {os.listdir(alone)}")


def test_json_of_a_bundled_font():
    code, text, err = tool("json", os.path.join(DGX, "src", "fonts", "TerminusTTFMedium12.c"))
    check(code == 0, f"json of a bundled font: {err.strip()}")
    if code == 0:
        font = json.loads(text)
        zero = font["glyphs"].get(str(ord("0")))
        check(font["name"] == "TerminusTTFMedium12" and zero and len(zero["rows"]) == zero["h"] and "#" in "".join(zero["rows"]),
              "the glyph of 0 has its rows of pixels")


def test_editor_round_trip(work):
    """The C of a bitmap font as the font editor reads and writes it (font-editor/FontC.js under node), against font2c,
    which writes it, and dgx_fonts.py, which reads it for editors: a font font2c makes now comes back from the editor
    byte for byte, and so does the stream the editor writes of it, which dgx_fonts.py reads as the editor does; the
    editor and dgx_fonts.py read the same glyphs from every bitmap font of DGX, and what the editor writes of one it
    reads back and writes again unchanged."""
    node = shutil.which("node")
    if not node:
        print("test_fonts.py: node is not installed, the reading and writing of the font editor is not checked")
        return

    def editor(*args):
        run = subprocess.run([node, os.path.join(HERE, "round_trip.js"), DGX] + list(args), capture_output=True, text=True)
        if run.returncode != 0:
            return {"error": run.stderr.strip()}
        return json.loads(run.stdout) if run.stdout.strip() else {}

    def glyphs_read(path):
        code, text, err = tool("json", path)
        if code != 0:
            return None
        return {cp: [g["w"], g["h"], g["xAdvance"], g["xOffset"], g["yOffset"], "|".join(g["rows"])] for cp, g in json.loads(text)["glyphs"].items()}

    made = os.path.join(work, "round-trip")
    os.makedirs(made, exist_ok=True)
    run = subprocess.run([os.path.join(work, "out", "font2c"), dejavu_file(), "14", "0x20", "0x7e", "0x410", "0x44f"], capture_output=True,
                         text=True, cwd=made)
    made_c = [f for f in os.listdir(made) if f.endswith(".c")]
    check(run.returncode == 0 and len(made_c) == 1, f"font2c makes a font for the editor: {run.stderr.strip()} {os.listdir(made)}")
    if made_c:
        path = os.path.join(made, made_c[0])
        read = editor("read", path)
        check(read.get("same"), f"the editor writes a font of font2c back byte for byte: {read.get('error', '')}")
        check(read.get("glyphs") is not None and read.get("glyphs") == glyphs_read(path), "the editor and dgx_fonts.py read a font of font2c alike")
        stream = os.path.join(made, "stream.c")
        editor("stream", path, stream)
        again = editor("read", stream) if os.path.exists(stream) else {"error": "no stream written"}
        check(again.get("same") and again.get("glyphs") == read.get("glyphs"),
              f"a stream the editor writes comes back from it byte for byte and with the same glyphs: {again.get('error', '')}")
        check(glyphs_read(stream) == read.get("glyphs"), "dgx_fonts.py reads a stream the editor writes as the editor does")
    for name in sorted(os.listdir(os.path.join(DGX, "src", "fonts"))):
        if not name.endswith(".c"):
            continue
        path = os.path.join(DGX, "src", "fonts", name)
        read = editor("read", path)
        if "no bitmap font" in read.get("error", ""):
            continue  # handwritten and dot fonts are not edited
        check("error" not in read, f"{name}: the editor reads it: {read.get('error')}")
        check(read.get("glyphs") == glyphs_read(path), f"{name}: the editor and dgx_fonts.py read the same glyphs")
        check(read.get("stable"), f"{name}: what the editor writes of it, it reads back and writes again unchanged")


def dejavu_file(name="DejaVuSans"):
    return subprocess.run(["fc-list", f":postscriptname={name}", "--format", "%{file}\n"], capture_output=True, text=True).stdout.split("\n")[0]


def glyphs_of(c_path, function):
    code, text, err = tool("json", c_path, "--font", function)
    return {chr(int(k)) for k in json.loads(text)["glyphs"]} if code == 0 else None


def test_style_order():
    """Among the faces of a family a regular one comes first, then Medium, then the rest, whatever the order of the
    files: checked on faces made up here, since the DejaVu fonts have no Medium."""
    import importlib.util
    spec = importlib.util.spec_from_file_location("dgx_fonts", TOOL)
    m = importlib.util.module_from_spec(spec)
    spec.loader.exec_module(m)
    check(m.style_rank("Regular") < m.style_rank("Medium") < m.style_rank("Bold") and m.style_rank("Book") == m.style_rank("Regular"),
          "Regular before Medium before Bold")
    fonts = [m.Font("/x/Poppins-Medium.ttf", 0, "Poppins", "Medium", False, "Poppins-Medium", "61-7a", 0),
             m.Font("/x/Poppins-Regular.ttf", 0, "Poppins", "Regular", False, "Poppins-Regular", "61-7a", 1),
             m.Font("/x/Poppins-Bold.ttf", 0, "Poppins", "Bold", False, "Poppins-Bold", "61-7a", 2)]
    _, rules, _ = m.parse_rules("source system\nallow * 1..\n")
    found = [f.style for _, f in m.candidates(fonts, rules, 12, letters="abc")]
    check(found == ["Regular", "Medium", "Bold"], f"the order of the styles: {found}")


def test_merged_declarations(work):
    """A need declared in two places with the same keywords is one need, and its face is picked once for the characters
    of both: here the first allowed face lacks a character of the second declaration, so the second face takes both."""
    with open(os.path.join(work, "mono-first.rules"), "w", encoding="utf-8") as f:
        f.write('source system\nallow "DejaVu Sans Mono" 1..\nallow "DejaVu Sans" 1..\n')
    with open(os.path.join(work, "merged.needs"), "w", encoding="utf-8") as f:
        f.write(f"component {DGX}\nrules mono-first.rules\nneed note /a/CMakeLists.txt\nsize 20px\nletters abc\n"
                "need note /b/CMakeLists.txt\nsize 20px\nletters \u1e9e\n")
    out = os.path.join(work, "out-merged")
    code, told, err = tool("build", os.path.join(work, "merged.needs"), out)
    check(code == 0 and "note: DejaVu Sans Book 20 px" in told, f"one face for the characters of both declarations: {err.strip()} {told.strip()}")
    if code == 0:
        glyphs = glyphs_of(os.path.join(out, "dgx_fonts.c"), "dgx_font_note")
        check(glyphs is not None and {"a", "b", "c", "\u1e9e"} <= glyphs, "the characters of both declarations are in the font")


def test_rules_paths(work):
    """A relative path in the rules (source dir, source list) and in a source list is taken from the file that names it,
    not from the current directory, which is the build directory under ninja."""
    fonts = os.path.join(work, "rules", "fonts")
    os.makedirs(fonts, exist_ok=True)
    shutil.copy(dejavu_file(), os.path.join(fonts, "Sans.ttf"))
    with open(os.path.join(work, "rules", "dir.rules"), "w", encoding="utf-8") as f:
        f.write("source dir fonts\nallow * 1..\n")
    with open(os.path.join(work, "rules", "list.rules"), "w", encoding="utf-8") as f:
        f.write("source list fonts/files.txt\nallow * 1..\n")
    with open(os.path.join(fonts, "files.txt"), "w", encoding="utf-8") as f:
        f.write("Sans.ttf\n")
    elsewhere = os.path.join(work, "elsewhere")
    os.makedirs(elsewhere, exist_ok=True)
    for rules in ("dir.rules", "list.rules"):
        run = subprocess.run([sys.executable, "-I", TOOL, "pick", os.path.join(work, "rules", rules), "12"], capture_output=True, text=True, cwd=elsewhere)
        check(run.returncode == 0 and os.path.join(fonts, "Sans.ttf") in run.stdout, f"{rules}: the font of a relative source is found: {run.stderr.strip()}")


def test_half_pixels(work):
    """A size that comes to a half pixel is rounded up: 1.25 mm at 10 px/mm is 13 px, not the even 12."""
    with open(os.path.join(work, "half.needs"), "w", encoding="utf-8") as f:
        f.write(f"component {DGX}\nboard pixels 300 300\nboard mm 30 30\nneed tt\nsize 1.25mm\npostscript DejaVuSans\nletters abc\n")
    out = os.path.join(work, "out-half")
    code, told, err = tool("build", os.path.join(work, "half.needs"), out)
    check(code == 0 and "#define DGX_FONT_TT_PX 13" in open(os.path.join(out, "dgx_fonts.h"), encoding="utf-8").read(), f"12.5 px is 13: {err.strip()}")


def test_characters_as_written(work):
    """A space among the letters of a need is a character like any other, and a text with a byte order mark is read
    without it."""
    with open(os.path.join(work, "space.needs"), "w", encoding="utf-8") as f:
        f.write(f"component {DGX}\nneed tt\nsize 12px\npostscript DejaVuSans\nletters  ab\n")
    out = os.path.join(work, "out-space")
    code, told, err = tool("build", os.path.join(work, "space.needs"), out)
    glyphs = glyphs_of(os.path.join(out, "dgx_fonts.c"), "dgx_font_tt") if code == 0 else None
    check(glyphs == {" ", "a", "b"}, f"a space among the letters is kept: {err.strip()} {glyphs}")
    bom = os.path.join(work, "bom.json")
    with open(bom, "w", encoding="utf-8-sig") as f:
        f.write('{"label": "xy"}')
    with open(os.path.join(work, "bom.needs"), "w", encoding="utf-8") as f:
        f.write(f"component {DGX}\nneed tt\nsize 12px\npostscript DejaVuSans\ntext {bom}\n")
    code, told, err = tool("build", os.path.join(work, "bom.needs"), out)
    glyphs = glyphs_of(os.path.join(out, "dgx_fonts.c"), "dgx_font_tt") if code == 0 else None
    check(glyphs == {"x", "y"}, f"a JSON with a byte order mark: {err.strip()} {glyphs}")
    code, told, err = build(work, "need Title\nsize 12px\npostscript DejaVuSans\nletters ab\nneed title\nsize 12px\npostscript DejaVuSans\nletters ab\n",
                            board=False, rules=False)
    check(code == 1 and "differ only in case" in err, f"two needs that differ only in case are refused: {err.strip()}")
    # the icons of an icon font are characters of the Private Use Area: they are letters like any other, and a soft
    # hyphen or a zero-width joiner is not
    po = os.path.join(work, "escapes.po")
    with open(po, "w", encoding="utf-8") as f:
        f.write('msgid ""\nmsgstr "header"\n\nmsgid "a\\x41\\101\\\\\\"\\q"\nmsgstr "\\u"\n')
    code, out, err = tool("letters", po)
    check(code == 0 and set(out.strip("\n")) == set('aA\\"qu'), f"the escapes of a .po: {out!r} {err.strip()}")
    icons = os.path.join(work, "icons.letters")
    with open(icons, "w", encoding="utf-8") as f:
        f.write("\uf010\uf002 a\u00ad\u200d")
    code, out, err = tool("letters", icons)
    check(code == 0 and set(out.strip("\n")) == {"\uf010", "\uf002", " ", "a"}, f"private-use characters are letters, format characters are not: {out!r} {err.strip()}")
    code, told, err = build(work, f"need icons\nsize 24px\npostscript DejaVuSans\ntext {icons}\n", board=False, rules=False)
    check(code == 1 and "lacks the characters" in err and "U+F010" in err, f"a private-use character reaches the check of the face: {err.strip()}")


def test_font2c_lines(work):
    """The lines of a list through font2c itself: options after the size, a range the font has none of, two files that
    would make one font, a line without -n beside a line with -n for the same font."""
    font2c = os.path.join(work, "out", "font2c")
    sans = dejavu_file()
    with open(os.path.join(work, "after.letters"), "w", encoding="utf-8") as f:
        f.write("xyz")
    with open(os.path.join(work, "after.list"), "w", encoding="utf-8") as f:
        f.write(f"{sans} 12 -f after.letters\n")
    run = subprocess.run([font2c, "-jo", os.path.join(work, "after.list"), "-o", os.path.join(work, "after")], capture_output=True, text=True)
    glyphs = glyphs_of(os.path.join(work, "after.c"), "after_DejaVuSansBook12") if run.returncode == 0 else None
    check(glyphs == {"x", "y", "z"}, f"-f after the size is the letters file, not a range: {run.stderr.strip()} {glyphs}")
    with open(os.path.join(work, "t.list"), "w", encoding="utf-8") as f:
        f.write(f"-t 2 {sans} 12 0x30 0x39\n")
    run = subprocess.run([font2c, "-jo", os.path.join(work, "t.list"), "-o", os.path.join(work, "t")], capture_output=True, text=True)
    check(run.returncode == 1 and "-t is advice for -x" in run.stderr, f"-t in a list is refused: {run.stderr.strip()}")
    alone = os.path.join(work, "alone-run")
    os.makedirs(alone, exist_ok=True)
    run = subprocess.run([font2c, sans, "12", "0x100000", "0x100010"], capture_output=True, text=True, cwd=alone)
    check(run.returncode == 1 and "none of the characters" in run.stderr and not os.listdir(alone),
          f"a range the font has none of: exit {run.returncode}, {run.stderr.strip()}, files {os.listdir(alone)}")
    copy = os.path.join(work, "copy")
    os.makedirs(copy, exist_ok=True)
    shutil.copy(sans, os.path.join(copy, "DejaVuSans.ttf"))
    with open(os.path.join(work, "twofiles.list"), "w", encoding="utf-8") as f:
        f.write(f"{sans} 12 0x30 0x39\ncopy/DejaVuSans.ttf 12 0x41 0x5a\n")
    run = subprocess.run([font2c, "-jo", os.path.join(work, "twofiles.list"), "-o", os.path.join(work, "twofiles")], capture_output=True, text=True)
    check(run.returncode == 1 and "both make the font DejaVuSansBook12" in run.stderr, f"two files of one name are refused: {run.stderr.strip()}")
    with open(os.path.join(work, "plain.list"), "w", encoding="utf-8") as f:
        f.write(f"-n digits {sans} 24 0x30 0x39\n{sans} 24 0x41 0x5a\n")
    run = subprocess.run([font2c, "-jo", os.path.join(work, "plain.list"), "-o", os.path.join(work, "plain")], capture_output=True, text=True)
    h = open(os.path.join(work, "plain.h"), encoding="utf-8").read() if run.returncode == 0 else ""
    c = open(os.path.join(work, "plain.c"), encoding="utf-8").read() if run.returncode == 0 else ""
    check("extern const dgx_font_t digits;" in h and "#define plain_DejaVuSansBook24 digits" in h and "const dgx_font_t digits =" in c,
          f"a line without -n keeps its name beside the -n name: {run.stderr.strip()}")


def soft_glyph(c_text, code_point, depth):
    """A glyph of a font of 2 or 4 bits a pixel as font2c wrote it: (the levels unpacked from its bytes, the levels of its
    picture in the comment), rows of numbers each, or None when it is not there."""
    m = re.search(r"\{\s*(\d+)\s*,\s*(\d+)\s*,\s*(\d+)\s*,[^}]*\}\s*/\*\s*%04X\s*\*/" % code_point, c_text)
    art = re.search(r"/\* %04X - \w+ \*/((?:\n/\* .* \*/)+)" % code_point, c_text)
    if not m or not art:
        return None
    at, w, h = (int(v) for v in m.groups())
    body = re.search(r"bitmaps\[\] = \{(.*?)\};", c_text, re.S).group(1)
    data = [int(x, 16) for x in re.findall(r"0x([0-9A-F]{2})", strip_c_comments(body))]
    pitch, mask = (w * depth + 7) // 8, (1 << depth) - 1
    unpacked = [[data[at + y * pitch + x * depth // 8] >> (8 - depth - x * depth % 8) & mask for x in range(w)] for y in range(h)]
    chars = " 123456789abcde#" if depth == 4 else " .+#"
    drawn = [[chars.index(c) for c in line[3:-3]] for line in art.group(1).strip("\n").split("\n")]
    return unpacked, drawn


def strip_c_comments(text):
    return re.sub(r"/\*.*?\*/", "", text, flags=re.S)


def test_depth(work):
    """Fonts of 2 and 4 bits a pixel, font2c -b and the bits of a need: the bytes are the levels the picture in the
    comment shows, packed as the header says; the model and the name say the depth; such a font and a font of one bit
    of the same face and size are two fonts; what is refused is told."""
    font2c = os.path.join(work, "out", "font2c")
    sans = dejavu_file()
    here = os.path.join(work, "depth")
    os.makedirs(here, exist_ok=True)
    for depth in (2, 4):
        run = subprocess.run([font2c, "-b", str(depth), sans, "16", "0x41", "0x42", "0x416", "0x416"], capture_output=True, text=True, cwd=here)
        path = os.path.join(here, f"DejaVuSansBook16Depth{depth}.c")
        check(run.returncode == 0 and os.path.exists(path), f"-b {depth} makes DejaVuSansBook16Depth{depth}.c: {run.stderr.strip()}")
        if run.returncode:
            continue
        c = open(path, encoding="utf-8").read()
        check(f".f_type = DGX_FONT_BITMAP_DEPTH{depth}," in c, f"-b {depth}: the model says the depth")
        for cp in (0x41, 0x416):
            got = soft_glyph(c, cp, depth)
            check(got is not None and got[0] == got[1] and any(0 < v < (1 << depth) - 1 for row in got[0] for v in row),
                  f"-b {depth} U+{cp:04X}: the bytes hold the levels of the picture, some of them between paper and ink")
        run = subprocess.run(["cc", "-std=gnu11", "-Wall", "-Wextra", "-c", f"-I{STUBS}", f"-I{os.path.join(DGX, 'include')}", path, "-o",
                              os.path.join(here, f"d{depth}.o")], capture_output=True, text=True)
        check(run.returncode == 0, f"-b {depth}: the font compiles: {run.stderr.strip()}")
        code, out, err = tool("json", path)
        check(code == 1 and f"{depth} bits a pixel" in err, f"-b {depth}: json for the editor is refused: {err.strip()}")
        node = shutil.which("node")
        if node:
            run = subprocess.run([node, os.path.join(HERE, "round_trip.js"), DGX, "read", path], capture_output=True, text=True)
            check("no bitmap font" in run.stdout, f"-b {depth}: the editor leaves the font as it is: {run.stdout.strip()} {run.stderr.strip()}")
    # what is refused
    for what, args, expected in (
            ("-b 3", ["-b", "3", sans, "16", "0x41", "0x41"], "-b takes 1, 2 or 4"),
            ("-b with a patch", ["-b", "4", "-p", os.path.join(DGX, "src", "fonts", "DroidSansRegular9.patch.json"), sans, "16", "0x41", "0x41"],
             "a font of 4 bits is not patched"),
            ("-b of a handwritten font", ["-b", "4", os.path.join(work, "no.json")], "a handwritten font is drawn by a pen"),
            ("-b of a font of bitmaps", ["-b", "4", os.path.join(work, "depth.bdf"), "16"], "has no gray")):
        if "bitmaps" in what:
            bdf_font(os.path.join(work, "depth.bdf"), 16)
        run = subprocess.run([font2c] + args, capture_output=True, text=True, cwd=here)
        check(run.returncode == 1 and expected in run.stderr, f"{what}: told '{expected}', got exit {run.returncode}: {run.stderr.strip()}")
    with open(os.path.join(work, "depth.list"), "w", encoding="utf-8") as f:
        f.write(f"-b 4 -n soft {sans} 16 0x41 0x5a\n-n hard {sans} 16 0x41 0x5a\n-b 2 -P {DGX} {sans} 16 0x41 0x41\n")
    run = subprocess.run([font2c, "-jo", os.path.join(work, "depth.list"), "-o", os.path.join(work, "depth")], capture_output=True, text=True)
    check(run.returncode == 1 and "a font of 2 bits is not patched" in run.stderr, f"-b with -P on a line is refused: {run.stderr.strip()}")
    run = subprocess.run([font2c, "-b", "4", "-jo", os.path.join(work, "depth.list"), "-o", os.path.join(work, "depth")], capture_output=True, text=True)
    check(run.returncode == 1 and "only -o, -P and -bin go on the command line" in run.stderr, f"-b beside -jo is refused: {run.stderr.strip()}")
    # a need of 4 bits beside one of one bit of the same face and size: two fonts, the depth told in the header
    title = os.path.join(HERE, "title.txt")
    code, out, err = build(work, f"need soft\nsize 16px\npostscript DejaVuSans\nbits 4\ntext {title}\n"
                                 f"need hard\nsize 16px\npostscript DejaVuSans\ntext {title}\n"
                                 f"need halftone\nsize 16px\npostscript DejaVuSans\nbits 2\ntext {title}\n")
    check(code == 0, f"needs with bits: {err.strip()}")
    if code == 0:
        c = open(os.path.join(work, "out", "dgx_fonts.c"), encoding="utf-8").read()
        h = open(os.path.join(work, "out", "dgx_fonts.h"), encoding="utf-8").read()
        arrays = sorted(re.findall(r"^static const uint8_t (\w+)_bitmaps\[\]", c, re.M))
        check(arrays == ["DejaVuSansBook16", "DejaVuSansBook16Depth2", "DejaVuSansBook16Depth4"], f"three fonts of three depths: {arrays}")
        check("at 16 px (16 px), 4 bits a pixel, made for this board" in h and "at 16 px (16 px), 2 bits a pixel, made for this board" in h,
              "the header tells the depth")
        check("4 bits a pixel" in out, f"so does the report of the build: {out.strip()}")
        run = subprocess.run(["cc", "-std=gnu11", "-Wall", "-Wextra", "-Wno-unused-parameter", "-c", f"-I{STUBS}", f"-I{os.path.join(DGX, 'include')}",
                              "-include", os.path.join(STUBS, "esp_log.h"), os.path.join(work, "out", "dgx_fonts.c"), "-o",
                              os.path.join(work, "out", "dgx_fonts.o")], capture_output=True, text=True)
        check(run.returncode == 0, f"the fonts of three depths compile: {run.stderr.strip()}")
    po = os.path.join(HERE, "strings.po")
    for what, needs, expected in (
            ("bits 3", f"need tag\nsize 16px\npostscript DejaVuSans\nbits 3\ntext {title}\n", "bits is 1, 2 or 4"),
            ("bits of a font as it is", f"need tag\ndgx font0ss\nbits 4\ntext {po}\nexcept {{}}\n", "bits do not apply"),
            ("bits with a patch", f"need tag\nsize 16px\npostscript DejaVuSans\nbits 4\n"
                                  f"patch {os.path.join(DGX, 'src', 'fonts', 'DroidSansRegular9.patch.json')}\ntext {title}\n",
             "a patch fixes a font of one bit a pixel"),
            ("one need of two depths", f"need tag /a/CMakeLists.txt\nsize 16px\npostscript DejaVuSans\nbits 4\ntext {title}\n"
                                       f"need tag /b/CMakeLists.txt\nsize 16px\npostscript DejaVuSans\ntext {title}\n",
             "at 16 px, 4 bits a pixel in /a/CMakeLists.txt, DejaVu Sans Book at 16 px in /b/CMakeLists.txt")):
        shutil.rmtree(os.path.join(work, "out", "dgx_fonts.c"), ignore_errors=True)
        code, out, err = build(work, needs)
        check(code == 1 and expected in err, f"{what}: told '{expected}', got exit {code}: {err.strip()}")


def test_font2c_long_paths(work):
    """A list and the output in a directory of a path over 1000 characters long: the paths of the list are taken from
    its directory, and the C and the header have their whole names."""
    font2c = os.path.join(work, "out", "font2c")
    deep = os.path.join(work, *(c * 200 for c in "lmnop"))
    os.makedirs(deep, exist_ok=True)
    shutil.copy(dejavu_file(), os.path.join(deep, "Sans.ttf"))
    with open(os.path.join(deep, "deep.list"), "w", encoding="utf-8") as f:
        f.write("-n deep_font Sans.ttf 12 0x41 0x42\n")
    run = subprocess.run([font2c, "-jo", os.path.join(deep, "deep.list"), "-o", os.path.join(deep, "deep")], capture_output=True, text=True)
    made = sorted(os.listdir(deep))
    check(run.returncode == 0 and made == ["Sans.ttf", "deep.c", "deep.h", "deep.list"] and
          glyphs_of(os.path.join(deep, "deep.c"), "deep_font") == {"A", "B"}, f"a list and an output deep down: {run.stderr.strip()} {made}")


def test_patches(work):
    """The fixes of the font editor: a patch found by the name of the font beside the needs, one named by a need, one
    of another size refused, a glyph of the patch of another size than the rendered one, rows of unequal length, a
    patch of several fonts found by what it holds."""
    pd = os.path.join(work, "patched")
    os.makedirs(pd, exist_ok=True)
    a_rows = ["#..#", ".##.", "#..#"]

    def patch(path, glyphs, version=2, font="DejaVuSansBook12", size=12):
        body = {"format": "dgx-font-patch", "formatVersion": version, "glyphs": glyphs}
        if version == 2:
            body.update({"font": font, "size": size})
        with open(path, "w", encoding="utf-8") as f:
            json.dump(body, f)

    patch(os.path.join(pd, "DejaVuSansBook12.patch.json"), {"0041": {"rows": a_rows, "xAdvance": 9, "xOffset": 1, "yOffset": -5}})
    with open(os.path.join(pd, "p.needs"), "w", encoding="utf-8") as f:
        f.write("need pat\nsize 12px\npostscript DejaVuSans\nletters AB\n")
    out = os.path.join(pd, "out")
    code, told, err = tool("build", os.path.join(pd, "p.needs"), out)
    check(code == 0 and "patched by" in told, f"a patch beside the needs, found by the name of the font: {err.strip()} {told.strip()}")
    if code == 0:
        code, text, err = tool("json", os.path.join(out, "dgx_fonts.c"), "--font", "dgx_font_pat")
        glyphs = json.loads(text)["glyphs"] if code == 0 else {}
        a = glyphs.get(str(ord("A")), {})
        check(a.get("rows") == a_rows and (a.get("w"), a.get("h"), a.get("xAdvance"), a.get("xOffset"), a.get("yOffset")) == (4, 3, 9, 1, -5),
              f"the glyph of the patch stands whole, of its own size and metrics: {a}")
        check(str(ord("B")) in glyphs and glyphs[str(ord("B"))]["rows"] != a_rows, "a glyph the patch has not is rendered")
    # a patch named by the need, of version 1, from another directory
    other = os.path.join(work, "other.patch.json")
    patch(other, {"0042": {"rows": ["##", "##"], "xAdvance": 3, "xOffset": 0, "yOffset": -2}}, version=1)
    with open(os.path.join(pd, "q.needs"), "w", encoding="utf-8") as f:
        f.write(f"need pat\nsize 12px\npostscript DejaVuSans\nletters AB\npatch {other}\n")
    code, told, err = tool("build", os.path.join(pd, "q.needs"), out)
    if code == 0:
        code, text, err = tool("json", os.path.join(out, "dgx_fonts.c"), "--font", "dgx_font_pat")
        glyphs = json.loads(text)["glyphs"] if code == 0 else {}
        check(glyphs.get(str(ord("B")), {}).get("rows") == ["##", "##"] and glyphs.get(str(ord("A")), {}).get("rows") != a_rows,
              "the patch the need names wins over the one found by name")
    else:
        check(False, f"a patch named by the need: {err.strip()}")
    # a patch of another size, named
    wrong = os.path.join(work, "wrong.patch.json")
    patch(wrong, {"0041": {"rows": a_rows}}, size=14)
    with open(os.path.join(pd, "r.needs"), "w", encoding="utf-8") as f:
        f.write(f"need pat\nsize 12px\npostscript DejaVuSans\nletters AB\npatch {wrong}\n")
    code, told, err = tool("build", os.path.join(pd, "r.needs"), out)
    check(code == 1 and "the patch is for the font DejaVuSansBook12 at 14 px" in err, f"a patch of another size is refused: {err.strip()}")
    # rows of unequal length
    patch(wrong, {"0041": {"rows": ["##", "###"]}})
    code, told, err = tool("build", os.path.join(pd, "r.needs"), out)
    check(code == 1 and "U+0041 are not all as long" in err, f"rows of unequal length are refused: {err.strip()}")
    # font2c alone: -P, a glyph of the patch the face has not, a handwritten font with -p
    font2c = os.path.join(out, "font2c")
    alone = os.path.join(work, "patch-alone")
    os.makedirs(alone, exist_ok=True)
    patch(os.path.join(pd, "DejaVuSansBook12.patch.json"), {"0041": {"rows": a_rows}, "10FFFD": {"rows": ["#"]}})
    run = subprocess.run([font2c, "-P", pd, dejavu_file(), "12", "0x41", "0x42"], capture_output=True, text=True, cwd=alone)
    check(run.returncode == 0 and "U+10FFFD of the patch is not in the face" in run.stderr and "patched by" in run.stdout,
          f"-P finds the patch, a glyph the face has not is told: {run.stderr.strip()}")
    run = subprocess.run([font2c, "-p", other, "font.json"], capture_output=True, text=True, cwd=alone)
    check(run.returncode == 1 and "a handwritten font is fixed in its editor" in run.stderr, f"-p with a handwritten font: {run.stderr.strip()}")
    # dgx_fonts.py reads a list with -p and -P as font2c does
    with open(os.path.join(pd, "p.list"), "w", encoding="utf-8") as f:
        f.write(f"-n listed -P . -p {other} {dejavu_file()} 12 0x41 0x42\n")
    with open(os.path.join(pd, "l.needs"), "w", encoding="utf-8") as f:
        f.write(f"list {os.path.join(pd, 'p.list')}\n")
    code, told, err = tool("build", os.path.join(pd, "l.needs"), out)
    check(code == 0 and "listed: from a list, 2 glyphs" in told, f"a list with -p and -P: {err.strip()} {told.strip()}")
    # a patch of several fonts, version 3, under a name of its own: every font finds its part in it
    md = os.path.join(work, "multi")
    os.makedirs(md, exist_ok=True)
    several = os.path.join(md, "fonts.patch.json")
    with open(several, "w", encoding="utf-8") as f:
        json.dump({"format": "dgx-font-patch", "formatVersion": 3, "fonts": [
            {"font": "DejaVuSansBook12", "size": 12, "glyphs": {"0041": {"rows": a_rows, "xAdvance": 9, "xOffset": 1, "yOffset": -5}}},
            {"font": "DejaVuSansBook14", "size": 14, "glyphs": {"0042": {"rows": ["##", "##"], "xAdvance": 3, "xOffset": 0, "yOffset": -2}}},
            {"font": "DejaVuSansBook30", "size": 30, "glyphs": {}}]}, f)
    with open(os.path.join(md, "m.needs"), "w", encoding="utf-8") as f:
        f.write("need small\nsize 12px\npostscript DejaVuSans\nletters AB\n"
                "need large\nsize 14px\npostscript DejaVuSans\nletters AB\n")
    mout = os.path.join(md, "out")
    code, told, err = tool("build", os.path.join(md, "m.needs"), mout)
    check(code == 0 and told.count(f"patched by {several}") == 2, f"a patch of several fonts beside the needs patches each: {err.strip()} {told.strip()}")
    if code == 0:
        small = json.loads(tool("json", os.path.join(mout, "dgx_fonts.c"), "--font", "dgx_font_small")[1])["glyphs"]
        large = json.loads(tool("json", os.path.join(mout, "dgx_fonts.c"), "--font", "dgx_font_large")[1])["glyphs"]
        check(small[str(ord("A"))]["rows"] == a_rows and small[str(ord("B"))]["rows"] != ["##", "##"] and
              large[str(ord("B"))]["rows"] == ["##", "##"] and large[str(ord("A"))]["rows"] != a_rows,
              "every font takes its own part of the patch, and only that")
    # two patches of one directory for one font
    shutil.copy(several, os.path.join(md, "again.patch.json"))
    code, told, err = tool("build", os.path.join(md, "m.needs"), mout)
    check(code == 1 and "one font comes from one patch" in err, f"two patches for one font beside the needs: {err.strip()}")
    os.remove(os.path.join(md, "again.patch.json"))
    # named by a need, but with no part for its font
    with open(os.path.join(md, "n.needs"), "w", encoding="utf-8") as f:
        f.write(f"need mid\nsize 13px\npostscript DejaVuSans\nletters AB\npatch {several}\n")
    code, told, err = tool("build", os.path.join(md, "n.needs"), mout)
    check(code == 1 and "the patch has no part for the font DejaVuSansBook13 at 13 px; its fonts: DejaVuSansBook12 at 12 px" in err,
          f"a patch of several fonts named for a font it has no part for: {err.strip()}")
    # the patches that come with the fonts of DGX: Droid Sans at 9 px made at build time takes src/fonts/DroidSansRegular9.patch.json
    droid = next((p for p in (os.path.expanduser("~/.wine/drive_c/windows/Fonts/droidsans.ttf"), "/usr/share/fonts/truetype/droid/DroidSans.ttf")
                  if os.path.exists(p)), None)
    if droid:
        with open(os.path.join(pd, "d.needs"), "w", encoding="utf-8") as f:
            f.write(f"need droid\nsize 9px\nsource {droid}\nletters %&A\n")
        code, told, err = tool("build", os.path.join(pd, "d.needs"), out)
        check(code == 0 and os.path.join(DGX, "src", "fonts", "DroidSansRegular9.patch.json") in told,
              f"a font made at build time takes the patch that comes with the font of DGX of the same name: {err.strip()} {told.strip()}")
    else:
        print("test_patches: no Droid Sans file here, the patch of a font of DGX is not tried")


def test_cmake(work):
    """project_include.cmake on the host, with the two ESP-IDF functions it uses as stubs: a configure and a build with
    needs from a CMakeLists, a needs file and a list, a list edited and a face the rules found changed, and the
    mistakes a CMakeLists can make."""
    cm = os.path.join(work, "cmake")
    os.makedirs(cm, exist_ok=True)
    sans = dejavu_file()
    with open(os.path.join(cm, "stub.c"), "w") as f:
        f.write("int dgx_stub;\n")
    with open(os.path.join(cm, "t.txt"), "w", encoding="utf-8") as f:
        f.write("tq")
    with open(os.path.join(cm, "fonts.rules"), "w", encoding="utf-8") as f:
        f.write('source system\nallow "DejaVu Sans" 1..\n')
    with open(os.path.join(cm, "x.needs"), "w", encoding="utf-8-sig") as f:
        f.write("need fromfile\nsize 12px\npostscript DejaVuSans\nletters [{]; \ntext t.txt\n"
                "need softfile\nsize 12px\npostscript DejaVuSans\nbits 4\ntext t.txt\n")
    with open(os.path.join(cm, "nope.needs"), "w", encoding="utf-8") as f:
        f.write("need gone\nsize 12px\npostscript DejaVuSans\nletters a\nromfs nope\n")
    with open(os.path.join(cm, "own.letters"), "w", encoding="utf-8") as f:
        f.write("xyz")
    with open(os.path.join(cm, "own.list"), "w", encoding="utf-8") as f:
        f.write(f"-n widget {sans} 12 -f own.letters\n")
    # the fixes of the font editor beside the CMakeLists, found by the name of the font
    with open(os.path.join(cm, "DejaVuSansBook12.patch.json"), "w", encoding="utf-8") as f:
        json.dump({"format": "dgx-font-patch", "formatVersion": 2, "font": "DejaVuSansBook12", "size": 12,
                   "glyphs": {"0074": {"rows": ["#.#", ".#.", "#.#"], "xAdvance": 5, "xOffset": 1, "yOffset": -3}}}, f)
    # rules that take their faces from a list of files, a copy of DejaVu Sans here: what the build picks by them
    os.makedirs(os.path.join(cm, "faces"), exist_ok=True)
    shutil.copy(sans, os.path.join(cm, "faces", "Sans.ttf"))
    with open(os.path.join(cm, "faces.txt"), "w", encoding="utf-8") as f:
        f.write("faces/Sans.ttf\n")
    with open(os.path.join(cm, "faces.rules"), "w", encoding="utf-8") as f:
        f.write('source list faces.txt\nallow "DejaVu Sans" 1..\n')
    with open(os.path.join(cm, "CMakeLists.txt"), "w", encoding="utf-8") as f:
        f.write(f"""cmake_minimum_required(VERSION 3.19)
project(dgx_fonts_on_the_host C)
set(COMPONENT_DIR "{DGX}")
set(COMPONENT_NAME dgx)
function(idf_build_get_property out name)
    set(${{out}} "{sys.executable}" PARENT_SCOPE)
endfunction()
function(idf_component_get_property out component property)
    set(${{out}} dgx PARENT_SCOPE)
endfunction()
add_library(dgx STATIC stub.c)
target_include_directories(dgx PRIVATE "{DGX}/include" "{STUBS}")
target_compile_options(dgx PRIVATE -include "{STUBS}/esp_log.h")
include("{DGX}/project_include.cmake")
dgx_fonts_board(PIXELS 320 240 MM 57.6 43.2)
if(CASE STREQUAL "faces")
    dgx_fonts_rules(faces.rules)
else()
    dgx_fonts_rules(fonts.rules)
endif()
if(CASE STREQUAL "good")
    dgx_font_need(brackets SIZE 12px LETTERS "[a;b]" TEXTS t.txt)
    dgx_font_need(soft SIZE 12px POSTSCRIPT DejaVuSans BITS 4 TEXTS t.txt)
    # values that are keywords of a need: characters, not keywords
    dgx_font_need(keywords SIZE 13px LETTERS "DGX" EXCEPT MONO TEXTS t.txt)
    dgx_font_needs_file(x.needs)
    dgx_font_list(own.list)
    # the scale by a rule on the display above: a frame of 160x120 points fits 320x240 twice
    dgx_fonts_scale(FIT 160 120)
elseif(CASE STREQUAL "faces")
    dgx_font_need(picked SIZE 12px TEXTS t.txt)
elseif(CASE STREQUAL "fraction")
    dgx_font_need(page SIZE 12pt POSTSCRIPT DejaVuSans TEXTS t.txt)
    # the scale in sixteenths: a frame of 240x200 points on 320x240 is 19/16
    dgx_fonts_scale(FIT 240 200 FRACTION)
elseif(CASE STREQUAL "missing")
    dgx_font_need(b SIZE 12px POSTSCRIPT DejaVuSans TEXTS none.txt)
elseif(CASE STREQUAL "twice")
    dgx_font_need(b SIZE 12px SIZE 14px POSTSCRIPT DejaVuSans TEXTS t.txt)
elseif(CASE STREQUAL "bits_twice")
    dgx_font_need(b SIZE 12px BITS 4 BITS 2 POSTSCRIPT DejaVuSans TEXTS t.txt)
elseif(CASE STREQUAL "no_value")
    dgx_font_need(b SIZE 12px POSTSCRIPT DejaVuSans TEXTS t.txt LETTERS)
elseif(CASE STREQUAL "scale_bad")
    dgx_fonts_scale(FIT 320)
elseif(CASE STREQUAL "romfs_empty")
    dgx_font_need(b SIZE 12px POSTSCRIPT DejaVuSans LETTERS a ROMFS)
elseif(CASE STREQUAL "romfs_two")
    dgx_font_need(b SIZE 12px POSTSCRIPT DejaVuSans LETTERS a ROMFS res other)
elseif(CASE STREQUAL "romfs_twice")
    dgx_font_need(b SIZE 12px POSTSCRIPT DejaVuSans ROMFS res LETTERS a ROMFS res)
elseif(CASE STREQUAL "romfs_label")
    dgx_font_need(b SIZE 12px POSTSCRIPT DejaVuSans LETTERS a ROMFS a:b)
elseif(CASE STREQUAL "romfs_nope")
    dgx_font_need(b SIZE 12px POSTSCRIPT DejaVuSans TEXTS t.txt ROMFS nope)
elseif(CASE STREQUAL "romfs_file_nope")
    dgx_font_needs_file(nope.needs)
endif()
""")

    def configure(case):
        build_dir = os.path.join(cm, f"build-{case}")
        run = subprocess.run(["cmake", "-S", cm, "-B", build_dir, "-G", "Ninja", f"-DCASE={case}"], capture_output=True, text=True)
        return build_dir, run

    build_dir, run = configure("good")
    check(run.returncode == 0, f"configure with needs: {run.stderr.strip()[-600:]}")
    if run.returncode == 0:
        needs = open(os.path.join(build_dir, "dgx_fonts", "needs.txt"), encoding="utf-8").read()
        check("letters [a;b]\n" in needs, "brackets and a semicolon of LETTERS reach the needs file")
        check("scale fit 160 120\n" in needs, "dgx_fonts_scale(FIT w h) reaches the needs file as a rule")
        check("need soft " in needs and "bits 4\n" in needs, "BITS reaches the needs file")
        check("letters DGX\nexcept MONO\n" in needs and "\nmono 1\n" not in needs[needs.find("need keywords"):],
              "LETTERS \"DGX\" and EXCEPT MONO are characters, not the keywords DGX and MONO")
        check("letters [{]; \n" in needs, "the letters of a needs file reach it as written, the space at the end too")
        check(f"text {os.path.join(cm, 't.txt')}" in needs and "need fromfile" in needs, "a needs file with a byte order mark is read")
        softfile = needs[needs.find("need softfile"):] if "need softfile" in needs else ""
        end = softfile.find("\nneed ")
        check("\nbits 4\n" in (softfile if end < 0 else softfile[:end + 1]), "the bits of a needs file reach it")
        ninja = open(os.path.join(build_dir, "build.ninja"), encoding="utf-8").read()
        check("own.letters" in ninja, "the file of -f in a list is an input of the rule")
        check("DejaVuSansBook12.patch.json" in ninja, "a patch beside the CMakeLists is an input of the rule")
        run = subprocess.run(["cmake", "--build", build_dir], capture_output=True, text=True)
        check(run.returncode == 0, f"build: {(run.stdout + run.stderr).strip()[-800:]}")
        if run.returncode == 0:
            h = open(os.path.join(build_dir, "dgx_fonts", "dgx_fonts.h"), encoding="utf-8").read()
            # a font is declared as its constant, or as another name of a font made once
            declared = lambda name: f"extern const dgx_font_t {name};" in h or re.search(rf"^#define {name} \w+$", h, re.M) is not None
            check(declared("dgx_font_brackets") and declared("dgx_font_fromfile") and declared("widget"), "the three fonts of the three ways are in the header")
            check("#define DGX_FONTS_SCALE 2\n" in h and "scale fit 160x120 on 320x240: 2" in run.stdout,
                  f"the scale of the rule, 2, in the header and told: {run.stdout.strip()[-300:]}")
            check(declared("dgx_font_soft") and "4 bits a pixel" in h, "the font of BITS 4 is in the header, its depth told")
            check(declared("dgx_font_softfile") and any(l.startswith("/* softfile:") and "4 bits a pixel" in l for l in h.splitlines()),
                  "the font of bits 4 in a needs file is in the header, its depth told")
            c = os.path.join(build_dir, "dgx_fonts", "dgx_fonts.c")
            # the three are one face at 12 px, so one font with the characters of all three
            check(set("[a;b]tq") <= (glyphs_of(c, "dgx_font_brackets") or set()), "the characters of LETTERS with brackets and a semicolon are in the font")
            check(set("[{]; tqxyz") <= (glyphs_of(c, "dgx_font_fromfile") or set()), "the characters of the needs file, the space too, are in the font")
            check(set("DGXtq") <= (glyphs_of(c, "dgx_font_keywords") or set()), "the characters of LETTERS \"DGX\" are in the font")
            check("widget: from a list, 12 glyphs" in run.stdout, f"a list's font that shares a need's font is counted: {run.stdout.strip()[-200:]}")
            check("patched by" in run.stdout, f"the font of the needs takes the patch beside the CMakeLists: {run.stdout.strip()[-300:]}")
            # a file a list names anew is an input of the rule: the list configures the project again
            with open(os.path.join(cm, "more.letters"), "w", encoding="utf-8") as f:
                f.write("w")
            with open(os.path.join(cm, "own.list"), "a", encoding="utf-8") as f:
                f.write(f"-n widget2 {sans} 12 -f more.letters\n")
            run = subprocess.run(["cmake", "--build", build_dir], capture_output=True, text=True)
            ninja = open(os.path.join(build_dir, "build.ninja"), encoding="utf-8").read()
            check(run.returncode == 0 and "more.letters" in ninja, f"a list edited configures the project again: {run.stdout.strip()[-300:]}")
    # the face the rules found is a dependency of the rule, by the depfile the script writes
    build_dir, run = configure("faces")
    check(run.returncode == 0, f"configure with rules of a list of faces: {run.stderr.strip()[-600:]}")
    if run.returncode == 0:
        run = subprocess.run(["cmake", "--build", build_dir], capture_output=True, text=True)
        depfile = os.path.join(build_dir, "dgx_fonts", "dgx_fonts.d")
        named = open(depfile, encoding="utf-8").read() if os.path.exists(depfile) else ""
        check(run.returncode == 0 and os.path.join(cm, "faces", "Sans.ttf") in named and os.path.join(cm, "faces.txt") in named,
              f"the depfile names the face the rules picked and their list of faces: {run.stdout.strip()[-300:]} {named}")
        run = subprocess.run(["cmake", "--build", build_dir], capture_output=True, text=True)
        check("no work to do" in run.stdout, f"nothing changed, nothing made: {run.stdout.strip()[-300:]}")
        os.utime(os.path.join(cm, "faces", "Sans.ttf"))
        run = subprocess.run(["cmake", "--build", build_dir], capture_output=True, text=True)
        check("DGX: the fonts of the program by its needs" in run.stdout, f"the face changed, the fonts made again: {run.stdout.strip()[-300:]}")
    # the scale in sixteenths, from the CMakeLists to the header
    build_dir, run = configure("fraction")
    check(run.returncode == 0, f"configure with a scale in sixteenths: {run.stderr.strip()[-600:]}")
    if run.returncode == 0:
        needs = open(os.path.join(build_dir, "dgx_fonts", "needs.txt"), encoding="utf-8").read()
        check("scale fit 240 200 fraction\n" in needs, "dgx_fonts_scale(FIT w h FRACTION) reaches the needs file as a rule")
        run = subprocess.run(["cmake", "--build", build_dir], capture_output=True, text=True)
        h = open(os.path.join(build_dir, "dgx_fonts", "dgx_fonts.h"), encoding="utf-8").read() if run.returncode == 0 else ""
        check("#define DGX_FONTS_SCALE 1.1875\n" in h and "#define DGX_FONTS_SCALE16 19 " in h and "#define DGX_FONT_PAGE_PX 14\n" in h
              and "scale fit 240x200 on 320x240, in sixteenths: 19/16, 1.1875" in run.stdout,
              f"the scale of the rule in sixteenths, 19/16, in the header and told, 12 pt made at 14 px: {(run.stdout + run.stderr).strip()[-300:]}")
    for case, expected in (("missing", "none.txt does not exist"), ("twice", "SIZE given twice"), ("bits_twice", "BITS given twice"),
                           ("no_value", "LETTERS without a value"),
                           ("scale_bad", "expected a number, FIT <w> <h>, FIT <w> <h> FRACTION or MM <x>"),
                           ("romfs_empty", "dgx_font_need(b): ROMFS without a label"), ("romfs_two", "dgx_font_need(b): ROMFS takes one label"),
                           ("romfs_twice", "dgx_font_need(b): ROMFS given twice"), ("romfs_label", "dgx_font_need(b): ROMFS 'a:b': a label"),
                           ("romfs_nope", "CMakeLists.txt: dgx_font_need(b): ROMFS nope: no dgx_romfs_create_partition_image(nope) declares"),
                           ("romfs_file_nope", "nope.needs:5: gone: ROMFS nope: no dgx_romfs_create_partition_image(nope) declares")):
        build_dir, run = configure(case)
        said = " ".join(run.stderr.split())  # CMake wraps its messages
        check(run.returncode != 0 and expected in said, f"{case}: told '{expected}': {said[-300:]}")


def test_licenses(work):
    """The fonts a program uses are listed with what their files say of their licenses; a deny of the program's rules
    holds for every way a font is asked for, and strict rules admit only what their allow lines name."""
    title = os.path.join(HERE, "title.txt")
    rules = os.path.join(work, "lic.rules")
    terminus = os.path.join(DGX, "src", "fonts", "TerminusTTFMedium12.c")
    with open(os.path.join(work, "lic.list"), "w", encoding="utf-8") as f:
        f.write(f"-n widget {dejavu_file('DejaVuSansMono')} 12 0x41 0x5a\n")

    def run(rules_text, needs, lists=""):
        with open(rules, "w", encoding="utf-8") as f:
            f.write(rules_text)
        path = os.path.join(work, "lic.needs")
        with open(path, "w", encoding="utf-8") as f:
            f.write(f"component {DGX}\nscale 4\nboard pixels 1280 800\nboard mm 217 136\nrules {rules}\n{lists}{needs}")
        shutil.rmtree(os.path.join(work, "lic"), ignore_errors=True)
        return tool("build", path, os.path.join(work, "lic"))

    exact = f"need keys /k/CMakeLists.txt\nsize 4mm\npostscript DejaVuSans\ntext {title}\n"
    as_is = f"need clock /c/CMakeLists.txt\ndgx TerminusTTFMedium12\nletters 0123456789:\n"
    program = f"need time /t/CMakeLists.txt\nfile {terminus}\nletters 0123456789:\n"
    picked = f"need text /p/CMakeLists.txt\nsize 12pt\nmono 1\ntext {title}\n"
    listed = f"list {os.path.join(work, 'lic.list')}\n"
    # the report: every font once, with its license, who uses it and how it came
    code, out, err = run("source system\nallow \"DejaVu Sans Mono\" 8..\n", exact + as_is + picked, listed)
    check(code == 0, f"a build with every kind of font: {err.strip()}")
    used = os.path.join(work, "lic", "fonts-used.txt")
    check("fonts-used.txt; make sure you may use every one of them" in out, f"the build tells where the list of fonts is: {out.strip()}")
    if code == 0:
        text = open(used, encoding="utf-8").read()
        check("\nDejaVu Sans Book\n" in text and "  used by: keys at 24 px, named by its PostScript name in /k/CMakeLists.txt" in text,
              "a face named exactly is listed with who named it")
        check("  used by: text at 48 px, picked by the rules, " in text and "  used by: a list at 12 px, " in text,
              "a face picked by the rules and a face of a list are listed once, with both uses")
        check(text.count("\nDejaVu Sans Mono Book\n") == 1, "one face, one entry")
        check("license URL: " in text, "what the font file says of its license is in the list")
        check("TerminusTTFMedium12, a font of DGX\n" in text and "made from: Terminus (TTF) Medium" in text and "SIL Open Font License 1.1" in text,
              "a font of DGX is listed with its origin from src/fonts/README.md")
        h = open(os.path.join(work, "lic", "dgx_fonts.h"), encoding="utf-8").read()
        check("fonts-used.txt beside this file" in h, "the header points at the list of fonts")
    # a deny holds for every way a font is asked for, and the message names both sides
    cases = [
        ("a face named exactly", 'deny "DejaVu Sans"\n', exact,
         "/k/CMakeLists.txt: keys asks for DejaVu Sans Book"),
        ("a font of DGX by its family", 'deny "Terminus*"\n', as_is, "/c/CMakeLists.txt: clock asks for TerminusTTFMedium12 of DGX"),
        ("a font of the program by its name", 'deny "TerminusTTF*"\n', program, "/t/CMakeLists.txt: time asks for TerminusTTFMedium12 of"),
        ("a font of the program by the family as written", 'deny "Terminus (TTF)*"\n', program, "/t/CMakeLists.txt: time asks for"),
        ("a font of a list", 'deny "DejaVu Sans Mono"\n', listed, "lic.list:1: the list asks for DejaVu Sans Mono Book"),
    ]
    for what, deny, needs, expected in cases:
        code, out, err = run(deny, needs if not needs.startswith("list") else exact.replace("DejaVuSans", "DejaVuSans-Bold"),
                             needs if needs.startswith("list") else "")
        check(code == 1 and expected in err and "lic.rules:1 denies it" in err, f"denied, {what}: got exit {code}: {err.strip()}")
    code, out, err = run('deny "DejaVu Sans" < 20\n', exact)
    check(code == 0, f"a deny with sizes leaves a face named exactly at another size: {err.strip()}")
    code, out, err = run('deny "Terminus*" < 20\n', as_is)
    check(code == 0, f"a deny with sizes leaves a font used as is, which has no size: {err.strip()}")
    # strict: only what an allow line names, however asked for
    code, out, err = run('strict\nallow "DejaVu Sans Mono" 8..\n', exact)
    check(code == 1 and "are strict and allow no such font" in err, f"strict rules refuse a face no allow line names: {err.strip()}")
    code, out, err = run('strict\nallow "DejaVu Sans" 100..\nallow "Terminus*" 100..\n', exact + as_is)
    check(code == 0, f"strict rules admit a font an allow line names, at any size: {err.strip()}")
    code, out, err = run('strict extra\n', exact)
    check(code == 1 and "strict takes nothing after it" in err, f"strict with words after it: {err.strip()}")
    # rules without sources: enough for denying, not for picking
    code, out, err = run('deny "Comic*"\n', picked)
    check(code == 1 and "no source of fonts" in err, f"rules that pick need a source: {err.strip()}")
    # every font of DGX has its row in src/fonts/README.md
    import importlib.util
    spec = importlib.util.spec_from_file_location("dgx_fonts", TOOL)
    m = importlib.util.module_from_spec(spec)
    spec.loader.exec_module(m)
    origins = m.dgx_origins(DGX, {})
    fonts = sorted(os.path.splitext(f)[0] for f in os.listdir(os.path.join(DGX, "src", "fonts")) if f.endswith(".c"))
    check(sorted(origins) == fonts, f"src/fonts/README.md has a row for every font of DGX and no other: {sorted(set(fonts) ^ set(origins))}")


def main():
    if not have_dejavu():
        print("test_fonts.py: DejaVu Sans and DejaVu Sans Mono are not installed (fontconfig), nothing checked")
        return 0
    work = tempfile.mkdtemp(prefix="dgx-fonts-")
    try:
        test_build(work)
        test_mistakes(work)
        test_needs_file(work)
        test_file_before_0_12(work)
        test_file_before_0_12_1(work)
        test_twice(work)
        test_lists(work)
        test_bitmap_font_in_a_list(work)
        test_json_of_a_bundled_font()
        test_style_order()
        test_merged_declarations(work)
        test_rules_paths(work)
        test_half_pixels(work)
        test_characters_as_written(work)
        test_font2c_lines(work)
        test_depth(work)
        test_font2c_long_paths(work)
        test_editor_round_trip(work)
        test_bin(work)
        test_romfs(work)
        test_away_from_a_build(work)
        test_scale_rules(work)
        test_patches(work)
        test_cmake(work)
        test_licenses(work)
    finally:
        shutil.rmtree(work, ignore_errors=True)
    if failures:
        print(f"test_fonts.py: {failures} failure(s)")
        return 1
    print("test_fonts.py: ok")
    return 0


if __name__ == "__main__":
    sys.exit(main())
