#!/usr/bin/env python3
"""What test/chips builds, made at its configure step from the sources DGX compiles there.

Both take DGX_DIR, the checkout of DGX the build takes.

options DGX_DIR SDKCONFIG_DEFAULTS
    Every bool option of DGX's Kconfig is named in the project's sdkconfig.defaults, as =y or as "is not set", so
    a new option is built on every chip from the day it comes, or left out by a line that says so.

calls DGX_DIR OUT_DIR SOURCE...
    The sources are those the component compiles for this chip and these options. Writes chips_headers.h, which
    includes every header of DGX this build can include, and chips_calls.c, an array with the address of every
    function those headers declare whose definition this build compiles, inline ones included: the program keeps the
    array, so each of them is linked. A function declared and defined nowhere fails.
"""
import os
import re
import sys

ROOT = ""  # DGX_DIR


def declarations(text):
    """The reading of declarations the documents are checked by, test/docs/test_docs.py of that checkout."""
    sys.path.insert(0, os.path.join(ROOT, "test", "docs"))
    from test_docs import declarations as of_docs
    return of_docs(text)


def read(path):
    with open(path, encoding="utf-8") as f:
        return f.read()


def options(defaults):
    kconfig = read(os.path.join(ROOT, "Kconfig"))
    bools = re.findall(r"^\s*config (DGX_\w+)\n\s+bool\b", kconfig, re.M)
    told = read(defaults)
    missing = [name for name in bools
               if not re.search(rf"^(CONFIG_{name}=y|# CONFIG_{name} is not set)$", told, re.M)]
    for name in missing:
        print(f"{defaults}: the option {name} of DGX is neither set nor left out (CONFIG_{name}=y, or "
              f"# CONFIG_{name} is not set)")
    if len(bools) < 30:
        print(f"only {len(bools)} bool options found in Kconfig: the reading of Kconfig is broken")
        return 1
    return 1 if missing else 0


def stripped(text):
    """The text with comments, strings and lines of the preprocessor taken out."""
    text = re.sub(r"/\*.*?\*/", " ", text, flags=re.S)
    text = re.sub(r"//[^\n]*", " ", text)
    text = re.sub(r'"(?:\\.|[^"\\])*"', '""', text)
    keep, cont = [], False
    for line in text.split("\n"):
        if cont or line.lstrip().startswith("#"):
            cont = line.rstrip().endswith("\\")
            keep.append("")
        else:
            keep.append(line)
    # the block of C++ around a header is file scope; its closing brace is left alone by definitions()
    return re.sub(r'extern\s+""\s*\{', " ", "\n".join(keep))


def definitions(text):
    """The functions named dgx_* a file defines at file scope, and whether each is static."""
    text, out, depth, head = stripped(text), {}, 0, []
    for ch in text:
        if ch == "{":
            if depth == 0:
                h = "".join(head)
                m = re.search(r"\b(dgx_[a-z0-9_]+)\s*\([^()]*(?:\([^()]*\)[^()]*)*\)\s*(?:__attribute__\s*\(\(.*\)\)\s*)*$", h, re.S)
                if m and "=" not in h[:m.start()] and not re.match(r"\s*(typedef|struct|enum|union)\b", h):
                    out[m.group(1)] = bool(re.search(r"\bstatic\b", h))
                head = []
            depth += 1
        elif ch == "}":
            depth = max(depth - 1, 0)
            head = []
        elif depth == 0:
            if ch == ";":
                head = []
            else:
                head.append(ch)
    return out


def public_headers():
    out = []
    for folder in ("", "bus", "drivers"):
        here = os.path.join(ROOT, "include", folder)
        out += sorted(os.path.join(folder, f) for f in os.listdir(here) if f.endswith(".h"))
    return out


def calls(out_dir, sources):
    compiled = {os.path.realpath(s) for s in sources}
    defined = {}  # name -> compiled or not
    for top, _, files in os.walk(os.path.join(ROOT, "src")):
        for f in files:
            if f.endswith(".c"):
                path = os.path.realpath(os.path.join(top, f))
                for name, static in definitions(read(path)).items():
                    if not static:
                        defined[name] = defined.get(name, False) or path in compiled
    headers, names, failed = [], [], []
    for header in public_headers():
        text = read(os.path.join(ROOT, "include", header))
        # a header deprecated as a whole only warns that it is: its calls are in the header it includes
        if re.search(r"\b\w+_h_is_deprecated\b", text):
            continue
        inline = set(definitions(text))
        declared = declarations(text)
        own = [n for n, _ in declared if n in defined]
        # a header of a bus or a panel this build does not compile may include what the chip lacks
        if header.startswith(("bus/", "drivers/")) and own and not any(defined[n] for n in own):
            continue
        headers.append(header)
        for name, head in declared:
            if "DGX_DEPRECATED" in head or name in names:
                continue
            if name in inline or defined.get(name):
                names.append(name)
            elif name not in defined:
                failed.append(f"include/{header}: {name}() is declared, and no source of src/ defines it")
    for line in failed:
        print(line)
    if len(names) < 200:
        print(f"only {len(names)} calls found: the reading of the headers is broken")
        return 1
    os.makedirs(out_dir, exist_ok=True)
    with open(os.path.join(out_dir, "chips_headers.h"), "w") as f:
        f.write("/* made by test/chips/chips.py: every header of DGX this build can include */\n#pragma once\n")
        f.write("#include \"sdkconfig.h\"\n")
        f.writelines(f"#include \"{h}\"\n" for h in headers)
    with open(os.path.join(out_dir, "chips_calls.c"), "w") as f:
        f.write("/* made by test/chips/chips.py: the address of every call of DGX this build compiles */\n")
        f.write("#include \"chips_headers.h\"\n\n")
        f.write("void *const chips_calls[] = {\n")
        f.writelines(f"    (void *){n},\n" for n in names)
        f.write("};\n")
        f.write(f"const unsigned chips_calls_count = {len(names)};\n")
    print(f"chips.py: {len(headers)} headers, {len(names)} calls")
    return 1 if failed else 0


def main(argv):
    global ROOT
    if len(argv) >= 2:
        ROOT = os.path.abspath(argv[1])
    if len(argv) == 3 and argv[0] == "options":
        return options(argv[2])
    if len(argv) >= 3 and argv[0] == "calls":
        return calls(argv[2], argv[3:])
    print(__doc__)
    return 2


if __name__ == "__main__":
    sys.exit(main(sys.argv[1:]))
