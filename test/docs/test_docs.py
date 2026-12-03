#!/usr/bin/env python3
"""
The documentation against the code, on the host: make -C test/docs

- Every function the headers of a program declare (Table 1 of docs/development-en.md) is named in docs/api-en.md;
  one of a panel driver or a bus may be named in docs/panels-en.md instead. Left out: a function marked DGX_DEPRECATED,
  which the table "Deprecated names" stands for, and one that docs/changes-1.0-en.md takes out of the headers of a
  program.
- Every link of the documents to a file of the repository, by a relative path or by its address on GitHub, finds the
  file, and a link to a heading finds the heading. Only in a checkout of git: the package leaves out the pictures of
  the documents, which are taken from GitHub.
"""
import os
import re
import subprocess
import sys

ROOT = os.path.abspath(os.path.join(os.path.dirname(__file__), "..", ".."))
GITHUB = re.compile(r"https://github\.com/jef-sure/esp32-component-dgx/(?:blob|tree)/main/([^#)\s]*)(#[^)\s]*)?$")

failures = []


def fail(what):
    failures.append(what)
    print("FAIL", what)


def read(path):
    with open(os.path.join(ROOT, path), encoding="utf-8") as f:
        return f.read()


# ---- the calls ----


def program_headers():
    """The headers of Table 1 of development-en.md that a program includes, <panel> and <bus> spread out."""
    text = read("docs/development-en.md")
    row = re.search(r"^\| a program \| (.*) \|$", text, re.M)
    if not row:
        fail("docs/development-en.md: no row 'a program' in the table of headers")
        return []
    out = []
    for name in re.findall(r"`([^`]+)`", row.group(1)):
        if "<" in name:
            pattern = re.escape(name).replace(re.escape("dgx_<bus>_esp32"), r"dgx_\w+_esp32").replace(re.escape("<panel>"), r"\w+").replace(
                re.escape("<font>"), r"\w+")
            folder = os.path.dirname(name)
            for f in sorted(os.listdir(os.path.join(ROOT, "include", folder))):
                if re.fullmatch(pattern, os.path.join(folder, f)):
                    out.append(os.path.join(folder, f))
        else:
            out.append(name)
    return [h for h in out if not h.startswith("fonts/")]


def declarations(text):
    """The function declarations and definitions at file scope: (name, its text), comments, strings and lines of the
    preprocessor taken out first."""
    text = re.sub(r"/\*.*?\*/", " ", text, flags=re.S)
    text = re.sub(r"//[^\n]*", " ", text)
    text = re.sub(r'"(?:\\.|[^"\\])*"', '""', text)
    lines, keep = text.split("\n"), []
    cont = False
    for line in lines:
        if cont or line.lstrip().startswith("#"):
            cont = line.rstrip().endswith("\\")
            keep.append("")
        else:
            keep.append(line)
    text = "\n".join(keep)
    # the block of C++ around a header is file scope; its closing brace is left alone below
    text = re.sub(r'extern\s+""\s*\{', " ", text)
    out, depth, cur = [], 0, []
    for ch in text:
        if ch == "{":
            depth += 1
            if depth == 1:
                cur.append("{")
            continue
        if ch == "}":
            if depth == 0:
                continue
            depth -= 1
            if depth == 0:
                out.append("".join(cur))
                cur = []
            continue
        if depth:
            continue
        if ch == ";":
            out.append("".join(cur))
            cur = []
        else:
            cur.append(ch)
    found = []
    for decl in out:
        head = decl.split("{")[0]
        if re.match(r"\s*(typedef|struct|enum|union)\b", head):
            continue
        m = re.search(r"\b(dgx_[a-z0-9_]+)\s*\(", head)
        if m and not re.search(r"\(\s*\*\s*" + m.group(1), head):
            found.append((m.group(1), head))
    return found


def leaving_names():
    """The calls docs/changes-1.0-en.md takes out of the headers of a program in 1.0."""
    text = read("docs/changes-1.0-en.md")
    m = re.search(r"^## Calls for drivers leave the headers of a program\n(.*?)^## ", text, re.S | re.M)
    if not m:
        fail("docs/changes-1.0-en.md: no section 'Calls for drivers leave the headers of a program'")
        return set()
    names = set(re.findall(r"`(dgx_[a-z0-9_]+)\(\)`", m.group(1)))
    # "dgx_read_buf_value_16() and the like": every form by the depth
    for base in list(names):
        names.add(base + "_*")
    return names


def leaving(name, names):
    if name in names:
        return True
    return any(n.endswith("_*") and re.fullmatch(re.escape(n[:-2]) + r"_\d+", name) for n in names)


def check_calls():
    api = read("docs/api-en.md")
    panels = read("docs/panels-en.md")
    gone = leaving_names()
    told = set(re.findall(r"\bdgx_[a-z0-9_]+\b", api))
    told_panels = set(re.findall(r"\bdgx_[a-z0-9_]+\b", panels))
    count = 0
    for header in program_headers():
        for name, head in declarations(read(os.path.join("include", header))):
            count += 1
            if "DGX_DEPRECATED" in head or leaving(name, gone):
                continue
            if name in told or (header.startswith(("drivers/", "bus/")) and name in told_panels):
                continue
            fail(f"include/{header}: {name}() is named in no document; docs/api-en.md is its place")
    if count < 300:
        fail(f"only {count} functions found in the headers of a program: the reading of the headers is broken")
    return count


# ---- the links ----


def anchors(path):
    """The anchors GitHub gives the headings of a document: lower case, the marks out, a space a dash, repeated ones
    numbered."""
    text = re.sub(r"```.*?```", "", read(path), flags=re.S)
    seen, out = {}, set()
    for heading in re.findall(r"^#{1,6}\s+(.*?)\s*#*\s*$", text, re.M):
        a = re.sub(r"<[^>]+>", "", heading).strip().lower()
        a = re.sub(r"[^\w\- ]", "", a).replace(" ", "-")
        n = seen.get(a, 0)
        out.add(a if n == 0 else f"{a}-{n}")
        seen[a] = n + 1
    for name in re.findall(r'<a\s+(?:name|id)="([^"]+)"', text):
        out.add(name)
    return out


def documents():
    """The documents git keeps, or None outside a checkout of git."""
    if not os.path.isdir(os.path.join(ROOT, ".git")):
        return None
    try:
        files = subprocess.run(["git", "-C", ROOT, "ls-files", "*.md"], capture_output=True, text=True, check=True).stdout.split()
    except (OSError, subprocess.CalledProcessError):
        return None
    return sorted(f for f in files if not f.startswith(("test/", "host/esp-idf/")) and os.path.exists(os.path.join(ROOT, f)))


def check_links():
    count = 0
    cache = {}
    docs = documents()
    if docs is None:
        return None
    for doc in docs:
        text = re.sub(r"```.*?```", "", read(doc), flags=re.S)
        text = re.sub(r"`[^`\n]*`", "", text)
        for url in re.findall(r"\]\(([^)\s]+)\)", text):
            if url.startswith(("http://", "https://", "mailto:")):
                m = GITHUB.match(url)
                if not m:
                    continue
                target, frag = m.group(1).rstrip("/"), m.group(2)
            else:
                path, _, frag = url.partition("#")
                frag = "#" + frag if frag else None
                target = os.path.normpath(os.path.join(os.path.dirname(doc), path)) if path else doc
            count += 1
            if not os.path.exists(os.path.join(ROOT, target)):
                fail(f"{doc}: {url}: no {target}")
                continue
            if frag and target.endswith(".md"):
                if target not in cache:
                    cache[target] = anchors(target)
                if frag[1:] not in cache[target]:
                    fail(f"{doc}: {url}: no heading {frag} in {target}")
    return count


def main():
    calls = check_calls()
    links = check_links()
    if failures:
        print(f"test_docs.py: {len(failures)} failed")
        sys.exit(1)
    print(f"test_docs.py: ok ({calls} functions, " + (f"{links} links)" if links is not None else "links not checked: no checkout of git)"))


if __name__ == "__main__":
    main()
