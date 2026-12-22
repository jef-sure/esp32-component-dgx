#!/usr/bin/env python3
"""Tests of tools/dgx_romfs.py: the image, its sums and block, the checks, the command line."""
import contextlib
import hashlib
import io
import os
import shutil
import struct
import subprocess
import sys
import tempfile
import unittest
import zlib
from unittest import mock

HERE = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(0, os.path.join(HERE, "..", "..", "tools"))
import dgx_romfs  # noqa: E402


def be(data, off):
    return struct.unpack(">I", data[off:off + 4])[0]


def word_sum(data):
    return sum(struct.unpack(">%dI" % (len(data) // 4), data)) & 0xFFFFFFFF


def run(*argv):
    """main() of the packer: (exit code, stderr)"""
    err = io.StringIO()
    with contextlib.redirect_stderr(err), contextlib.redirect_stdout(io.StringIO()):
        code = dgx_romfs.main(["dgx_romfs.py"] + [str(a) for a in argv])
    return code, err.getvalue()


def run_out(*argv):
    out = io.StringIO()
    with contextlib.redirect_stderr(io.StringIO()), contextlib.redirect_stdout(out):
        code = dgx_romfs.main(["dgx_romfs.py"] + [str(a) for a in argv])
    return code, out.getvalue()


def tree(root):
    files, dirs = {}, set()
    for base, ds, fs in os.walk(root):
        rel = os.path.relpath(base, root)
        for d in ds:
            dirs.add(os.path.normpath(os.path.join(rel, d)).replace(os.sep, "/"))
        for f in fs:
            with open(os.path.join(base, f), "rb") as h:
                files[os.path.normpath(os.path.join(rel, f)).replace(os.sep, "/")] = h.read()
    return files, dirs


def genromfs_image(root, order=sorted):
    """the image genromfs makes of the directory root, laid out without the packer: the "." of the root is its own
    header and every other "." and ".." a hard link, a directory has the execute bit, 8, the names come in the order
    given, and the size field ends with the last entry, the zeros that pad the image to 1024 after it not counted"""
    out = bytearray(b"-rom1fs-" + bytes(8) + b"rom 6949a1b2" + bytes(4))
    top = len(out)

    def lay(path, own, parent):
        names = [".", ".."] + order(os.listdir(path), key=os.fsencode)
        for name in names:
            off, raw, data = len(out), os.fsencode(name), b""
            head = 16 + len(raw) + 16 - len(raw) % 16  # a zero at least ends the name
            full = os.path.join(path, name)
            if off == top:
                kind, spec = 1 | 8, off
            elif name in (".", ".."):
                kind, spec = 0, own if name == "." else parent
            elif os.path.isdir(full):
                kind, spec = 1 | 8, off + head
            else:
                with open(full, "rb") as f:
                    kind, spec, data = 2, 0, f.read()
            out.extend(bytes(16) + raw + bytes(head - 16 - len(raw)) + data + bytes(-len(data) % 16))
            if kind & 1 and off != top:
                lay(full, off, own)
            struct.pack_into(">III", out, off, (0 if name == names[-1] else len(out)) | kind, spec, len(data))
            struct.pack_into(">I", out, off + 12, -word_sum(bytes(out[off:off + head])) & 0xFFFFFFFF)

    lay(root, top, top)
    struct.pack_into(">I", out, 8, len(out))
    struct.pack_into(">I", out, 12, -word_sum(bytes(out[:512])) & 0xFFFFFFFF)
    return bytes(out) + bytes(-len(out) % 1024)


class Base(unittest.TestCase):
    def setUp(self):
        self.tmp = tempfile.mkdtemp(prefix="romfs-test-")
        self.addCleanup(shutil.rmtree, self.tmp, True)
        self.src = self.make_source()

    def path(self, *p):
        return os.path.join(self.tmp, *p)

    def make_source(self):
        src = self.path("src")
        os.makedirs(os.path.join(src, "d", "e"))
        for name, data in (("a.txt", b"abc"), ("empty", b""), ("d/b.bin", bytes(range(100))),
                           ("пример.txt", "привет".encode())):
            with open(os.path.join(src, name), "wb") as f:
                f.write(data)
        return src

    def pack(self, *extra, src=None):
        img = self.path("out.romfs")
        code, err = run("pack", src or self.src, img, *extra)
        self.assertEqual(code, 0, err)
        with open(img, "rb") as f:
            return f.read()


class Packing(Base):
    def test_round_trip(self):
        image = dgx_romfs.read(self.pack("--volume", "vol", "--version", "1.4"))
        files, dirs = tree(self.src)
        self.assertEqual({p: d for p, (_, d) in image.files.items()}, files)
        self.assertEqual(set(image.dirs), dirs)
        self.assertEqual(image.volume, "vol")
        out = self.path("out")
        code, err = run("extract", self.path("out.romfs"), out)
        self.assertEqual(code, 0, err)
        self.assertEqual(tree(out), (files, dirs))

    def test_extract_on_windows(self):
        for name in ("..\\up", "C:x", "d\\e/f", "a:stream"):
            img, out = self.path("w.romfs"), self.path("out")
            with open(img, "wb") as f:
                f.write(dgx_romfs.pack([("a.txt", b"abc"), (name, b"x")], "w", None, 16))
            with mock.patch.object(dgx_romfs.os, "name", "nt"):
                code, err = run("extract", img, out)
            self.assertEqual(code, 1)
            self.assertIn(name.split("/")[0], err)
            self.assertFalse(os.path.exists(out))
            self.assertEqual(run("extract", img, out)[0], 0)  # a name as any other here
            shutil.rmtree(out)

    def test_deterministic(self):
        first = self.pack()
        for base, _, fs in os.walk(self.src):
            for f in fs:
                os.utime(os.path.join(base, f), (1, 1))
        self.assertEqual(first, self.pack())
        self.assertEqual(first, self.pack())

    def test_order(self):
        src = self.path("many")
        os.makedirs(os.path.join(src, "z"))
        for n in ("b", "B", "a", "é", "aa", "a.b", "z/y", "z/Y"):
            with open(os.path.join(src, n), "wb") as f:
                f.write(b"x")
        image = dgx_romfs.read(self.pack(src=src))
        names = [p.encode() for p, _, _, _ in image.entries if "/" not in p]
        self.assertEqual(names, sorted(names))
        sub = [p.encode() for p, _, _, _ in image.entries if p.startswith("z/")]
        self.assertEqual(sub, sorted(sub))
        self.assertEqual(dgx_romfs.main(["x", "check", self.path("out.romfs")]), 0)

    def test_align(self):
        for align in (16, 64, 4096):
            image = dgx_romfs.read(self.pack("--align", align))
            self.assertEqual(image.align, align)
            self.assertTrue(image.files)
            for path, (off, data) in image.files.items():
                self.assertEqual(off % align, 0, path)
        for bad in (24, 8, 8192, 0):
            code, err = run("pack", self.src, self.path("bad.romfs"), "--align", bad)
            self.assertEqual(code, 1)
            self.assertIn("dgx_romfs: ", err)
            self.assertIn("align", err)

    def test_checksums(self):
        data = self.pack("--align", 64)
        size = be(data, 8)
        self.assertEqual(size % 1024, 0)
        self.assertEqual(data[:8], b"-rom1fs-")
        self.assertEqual(word_sum(data[:min(512, size)]), 0)
        off = 16 + ((data.index(b"\0", 16) - 16 + 1 + 15) // 16) * 16
        seen = 0
        while off:
            name_end = data.index(b"\0", off + 16)
            head = 16 + ((name_end - (off + 16) + 1 + 15) // 16) * 16
            self.assertEqual(word_sum(data[off:off + head]), 0, off)
            seen += 1
            off = be(data, off) & ~15
        self.assertGreaterEqual(seen, 6)

    def test_links_resolve(self):
        """Linux follows a hard link to the header it names until it meets a file or a directory"""
        data = self.pack("--align", 64)
        size = be(data, 8)
        first = 16 + ((data.index(b"\0", 16) - 16 + 1 + 15) // 16) * 16
        self.assertEqual(be(data, first) & 7, 1)
        self.assertEqual(be(data, first + 4), first)
        seen, off = 0, first
        todo = [first]
        headers = set()
        while todo:
            off = todo.pop()
            while off:
                self.assertNotIn(off, headers)
                headers.add(off)
                kind = be(data, off) & 7
                if kind == 1 and be(data, off + 4) != off:
                    todo.append(be(data, off + 4))
                off = be(data, off) & ~15
        for off in sorted(headers):
            pos, steps = off, 0
            while be(data, pos) & 7 == 0:
                self.assertLess(be(data, pos + 4), size)
                self.assertNotEqual(be(data, pos + 4), pos, "a link to itself")
                pos = be(data, pos + 4)
                steps += 1
                self.assertLessEqual(steps, 2)
            self.assertIn(be(data, pos) & 7, (1, 2))
            seen += 1
        self.assertGreaterEqual(seen, 8)

    def test_block(self):
        data = self.pack("--version", "1.4", "--align", 64)
        size = be(data, 8)
        self.assertEqual(data[size:size + 8], b"dgxromfs")
        length = be(data, size + 8)
        self.assertEqual(len(data), size + length)
        self.assertEqual(be(data, size + length - 4), zlib.crc32(data[:size + length - 4]))
        image = dgx_romfs.read(data)
        self.assertEqual((image.version, image.align), ("1.4", 64))
        plain = dgx_romfs.read(self.pack())
        self.assertIsNone(plain.version)
        self.assertEqual(plain.align, 16)
        data = self.pack()
        size = be(data, 8)
        fields = data[size + 12:len(data) - 4]
        self.assertEqual(struct.unpack(">HH", fields[:4]), (2, 4))
        self.assertEqual(len(fields), 8)

    def test_program(self):
        data = self.pack("--program", "panel43 2")
        self.assertEqual(dgx_romfs.read(data, strict=True).program, ("panel43", 2))
        size = be(data, 8)
        self.assertEqual(data[size + 20:len(data) - 4], struct.pack(">HHI", 3, 11, 2) + b"panel43\0")
        entries = [("a.txt", b"abc")]
        image = dgx_romfs.read(dgx_romfs.pack(entries, "res", "1.4", 16, program=("panel43", 2)))
        self.assertEqual((image.version, image.align, image.program), ("1.4", 16, ("panel43", 2)))
        for number in (0, 0xFFFFFFFF):
            name = "aZ09_.+-" + "n" * 23  # 31
            image = dgx_romfs.read(self.pack("--program", "%s %d" % (name, number)))
            self.assertEqual(image.program, (name, number))

    def test_no_program(self):
        data = self.pack("--version", "1.4", "--align", 64)
        self.assertIsNone(dgx_romfs.read(data).program)
        # the bytes of a pack that names no program are those packs had before they could name one
        self.assertEqual(hashlib.sha256(data).hexdigest(), "fbd7317824c38a1d508541b55b765e524ce3b078012018d43e23dadee4c60571")

    def test_unknown_tag_skipped(self):
        data = self.pack("--version", "1.4")
        size = be(data, 8)
        body = data[size + 12:len(data) - 4]
        body = struct.pack(">HH", 99, 3) + b"xyz\0" + body + struct.pack(">HH", 98, 0)
        length = 8 + 4 + len(body) + 4
        head = data[:size] + b"dgxromfs" + struct.pack(">I", length) + body
        image = dgx_romfs.read(head + struct.pack(">I", zlib.crc32(head)))
        self.assertEqual((image.version, image.align), ("1.4", 16))

    def test_stale_bytes_after_block_ignored(self):
        data = self.pack("--version", "2")
        image = dgx_romfs.read(data + b"\xff" * 5000)
        self.assertEqual(image.version, "2")

    def test_empty_inputs(self):
        empty = self.path("nothing")
        os.makedirs(empty)
        image = dgx_romfs.read(self.pack(src=empty))
        self.assertEqual((image.files, image.dirs), ({}, []))
        self.assertEqual(be(self.pack(src=empty), 8) % 1024, 0)


class Checking(Base):
    def corrupt(self, image, at):
        bad = bytearray(image)
        bad[at] ^= 0x01
        path = self.path("bad.romfs")
        with open(path, "wb") as f:
            f.write(bad)
        return run("check", path)

    def test_check_catches(self):
        data = self.pack("--version", "1.0")
        path = self.path("good.romfs")
        with open(path, "wb") as f:
            f.write(data)
        self.assertEqual(run("check", path)[0], 0)
        image = dgx_romfs.read(data)
        size = be(data, 8)
        first = 16 + ((data.index(b"\0", 16) - 16 + 1 + 15) // 16) * 16
        a_off = image.files["a.txt"][0]
        for label, at in (("volume header", 9), ("volume name", 17), ("file header", first + 1),
                          ("file data", a_off), ("block", size + 14), ("block crc", len(data) - 1)):
            code, err = self.corrupt(data, at)
            self.assertEqual(code, 1, label)
            self.assertRegex(err, r"^dgx_romfs: .+", label)
        for cut in (1, 10, len(data) - size + 3):
            bad = self.path("cut.romfs")
            with open(bad, "wb") as f:
                f.write(data[:len(data) - cut])
            code, err = run("check", bad)
            self.assertEqual(code, 1, cut)
            self.assertIn("dgx_romfs: ", err)

    def check(self, data):
        path = self.path("c.romfs")
        with open(path, "wb") as f:
            f.write(data)
        return run("check", path)

    def test_every_damaged_byte_of_block(self):
        data = self.pack("--version", "1.0")
        size = be(data, 8)
        for at in range(size, len(data)):
            code, err = self.corrupt(data, at)
            self.assertEqual(code, 1, at - size)
            self.assertIn("dgx_romfs: ", err)

    def test_every_cut_of_block(self):
        data = self.pack("--version", "1.0")
        size = be(data, 8)
        for length in range(size + 1, len(data)):
            code, err = self.check(data[:length])
            self.assertEqual(code, 1, length - size)
            self.assertIn("dgx_romfs: ", err)

    def test_magic_and_data_damaged(self):
        data = bytearray(self.pack())
        data[be(data, 8)] ^= 1
        data[dgx_romfs.read(bytes(data)).files["a.txt"][0]] ^= 1
        self.assertEqual(self.check(data)[0], 1)

    def test_bytes_after_image(self):
        data = self.pack()
        self.assertEqual(self.check(data[:be(data, 8)])[0], 0)  # no block, as genromfs makes an image
        self.assertEqual(self.check(data[:be(data, 8)] + b"\xff" * 100)[0], 1)
        dgx_romfs.read(data[:be(data, 8)] + b"\xff" * 100)

    def test_dump_of_a_partition(self):
        data = self.pack("--version", "2")
        with open(os.path.join(self.src, "big"), "wb") as f:
            f.write(b"\x5a" * 20000)
        older = self.pack("--version", "1")
        self.assertGreater(len(older), len(data))
        for dump in (data + b"\xff" * 5000, data + older[len(data):]):
            code, err = self.check(dump)
            self.assertEqual(code, 0, err)
            for at in range(be(data, 8), len(data)):
                bad = bytearray(dump)
                bad[at] ^= 1
                self.assertEqual(self.check(bad)[0], 1, at - be(data, 8))

    def headers(self, data):
        """{path: offset of the header} of every header, "." and ".." included"""
        found = {}

        def walk(off, prefix):
            while off:
                name = data[off + 16:data.index(b"\0", off + 16)].decode()
                found[prefix + name] = off
                if be(data, off) & 7 == 1 and name != ".":
                    walk(be(data, off + 4), prefix + name + "/")
                off = be(data, off) & ~15

        walk(16 + ((data.index(b"\0", 16) - 16 + 1 + 15) // 16) * 16, "")
        return found

    def patched(self, data, off, word, value):
        """data with a word of the header at off set, its sum and the block's place kept right; no block"""
        bad = bytearray(data[:be(data, 8)])
        struct.pack_into(">I", bad, off + 4 * word, value)
        head = 16 + ((bad.index(b"\0", off + 16) - (off + 16) + 1 + 15) // 16) * 16
        bad[off + 12:off + 16] = bytes(4)
        struct.pack_into(">I", bad, off + 12, -word_sum(bytes(bad[off:off + head])) & 0xFFFFFFFF)
        return bytes(bad)

    def test_wrong_links(self):
        data = self.pack()
        h = self.headers(data)
        for path, spec in (("d/.", h["."]), ("d/..", h["d"]), ("d/e/.", h["d"]), ("d/e/..", h["."]),
                           ("..", h["d"])):
            bad = self.patched(data, h[path], 1, spec)
            code, err = self.check(bad)
            self.assertEqual(code, 1, path)
            self.assertIn("points", err, path)
            dgx_romfs.read(bad)  # reading does not depend on the links
        self.assertEqual(be(data, h["d/e/.."] + 4), h["d"])
        self.assertEqual(be(data, h["d/.."] + 4), h["."])

    def test_directory_with_only_dot(self):
        data = self.pack()
        h = self.headers(data)
        bad = self.patched(data, h["d/e/."], 0, 0)  # the last entry, a hard link
        code, err = self.check(bad)
        self.assertEqual(code, 1)
        self.assertIn(". and ..", err)

    def test_deep_nesting(self):
        most, limit = dgx_romfs.MAX_PATH, sys.getrecursionlimit()
        try:
            dgx_romfs.MAX_PATH = 100000
            sys.setrecursionlimit(20000)
            data = dgx_romfs.pack([("/".join(["a"] * 3000), b"")], "v", None, 16)
        finally:
            dgx_romfs.MAX_PATH = most
            sys.setrecursionlimit(limit)
        with self.assertRaisesRegex(dgx_romfs.RomfsError, "255"):
            dgx_romfs.read(data)
        code, err = self.check(data)
        self.assertEqual(code, 1)
        self.assertIn("255", err)

    def test_longest_path_reads(self):
        path = "/".join(["a"] * 128)  # 255 bytes, the deepest a pack can be
        data = dgx_romfs.pack([(path, b"x")], "v", None, 16)
        self.assertEqual(dgx_romfs.read(data, strict=True).files[path][1], b"x")

    def test_check_program_of_block(self):
        data = self.pack()
        size = be(data, 8)
        for value in (b"", bytes(4), bytes(4) + b"n" * 32, bytes(4) + b"a b"):
            body = data[size + 12:len(data) - 4] + struct.pack(">HH", 3, len(value)) + value + bytes(-len(value) % 4)
            head = data[:size] + b"dgxromfs" + struct.pack(">I", 8 + 4 + len(body) + 4) + body
            with open(self.path("bad.romfs"), "wb") as f:
                f.write(head + struct.pack(">I", zlib.crc32(head)))
            code, err = run("check", self.path("bad.romfs"))
            self.assertEqual(code, 1, value)
            self.assertIn("program in the block", err)

    def test_check_align_of_block(self):
        # a block that promises more alignment than the data has is refused
        data = self.pack("--align", 16)
        size = be(data, 8)
        body = struct.pack(">HHI", 2, 4, 4096)
        head = data[:size] + b"dgxromfs" + struct.pack(">I", 8 + 4 + len(body) + 4) + body
        path = self.path("a.romfs")
        with open(path, "wb") as f:
            f.write(head + struct.pack(">I", zlib.crc32(head)))
        code, err = run("check", path)
        self.assertEqual(code, 1)
        self.assertIn("multiple of 4096", err)

    def test_not_romfs(self):
        path = self.path("junk")
        with open(path, "wb") as f:
            f.write(b"hello" * 300)
        code, err = run("check", path)
        self.assertEqual(code, 1)
        self.assertIn("rom1fs", err)

    def test_list(self):
        self.pack()
        code, out = run_out("list", self.path("out.romfs"))
        self.assertEqual(code, 0)
        lines = out.splitlines()
        image = dgx_romfs.read(self.pack())
        self.assertIn("d/", lines)
        self.assertIn("d/e/", lines)
        self.assertIn("%d %d d/b.bin" % (image.files["d/b.bin"][0], 100), lines)
        self.assertIn("%d 0 empty" % image.files["empty"][0], lines)
        self.assertLess(lines.index("d/"), lines.index("d/e/"))


class Limits(Base):
    def test_limits(self):
        img = self.path("l.romfs")
        code, err = run("pack", self.src, img, "--volume", "v" * 32)
        self.assertEqual(code, 1)
        self.assertIn("31", err)
        code, err = run("pack", self.src, img, "--version", "1" * 64)
        self.assertEqual(code, 1)
        self.assertIn("63", err)
        self.assertEqual(run("pack", self.src, img, "--volume", "v" * 31, "--version", "1" * 63)[0], 0)
        long = self.path("long")
        deep = os.path.join(long, *["d" * 100] * 2)
        os.makedirs(deep)
        with open(os.path.join(deep, "f" * 56), "wb") as f:
            f.write(b"x")
        code, err = run("pack", long, img)  # 100 + 1 + 100 + 1 + 56 = 258
        self.assertEqual(code, 1)
        self.assertIn("255", err)
        with open(os.path.join(deep, "g" * 54), "wb") as f:
            f.write(b"x")  # 256
        os.remove(os.path.join(deep, "f" * 56))
        code, err = run("pack", long, img)
        self.assertEqual(code, 1)
        self.assertIn("255", err)
        os.remove(os.path.join(deep, "g" * 54))
        with open(os.path.join(deep, "h" * 53), "wb") as f:
            f.write(b"x")  # 255
        self.assertEqual(run("pack", long, img)[0], 0)

    def test_program_limits(self):
        img = self.path("p.romfs")
        for program, said in (("panel43", "a name and a number"), ("panel43 ", "a name and a number"), ("", "a name and a number"),
                              ("panel43 2 3", "a name and a number"), ("pa nel 2", "a name and a number"),
                              ("panel43  2", "a name and a number"), ("panel43 -1", "'-1'"), ("panel43 two", "'two'"),
                              ("panel43 0x2", "'0x2'"), ("panel43 \u0662", "\u0662"), ("panel43 4294967296", "4294967295"),
                              ("панель 2", "letters"), ("a/b 2", "letters"), ("n" * 32 + " 2", "31")):
            code, err = run("pack", self.src, img, "--program", program)
            self.assertEqual(code, 1, program)
            self.assertIn("dgx_romfs: program", err)
            self.assertIn(said, err)
            self.assertFalse(os.path.exists(img))
        code, err = run("pack", self.src, img, "--no-block", "--program", "a 1")
        self.assertEqual(code, 1)
        self.assertIn("without a block", err)

    def test_name_limit_of_linux(self):
        os.makedirs(self.path("n"))
        with open(self.path("n", "x" * 127), "wb") as f:
            f.write(b"x")
        self.assertEqual(run("pack", self.path("n"), self.path("n.romfs"))[0], 0)
        with open(self.path("n", "y" * 128), "wb") as f:
            f.write(b"x")
        code, err = run("pack", self.path("n"), self.path("n.romfs"))
        self.assertEqual(code, 1)
        self.assertIn("127", err)

    def test_max(self):
        data = self.pack()
        img = self.path("m.romfs")
        self.assertEqual(run("pack", self.src, img, "--max", len(data))[0], 0)
        code, err = run("pack", self.src, img, "--max", len(data) - 1)
        self.assertEqual(code, 1)
        self.assertIn("1 byte missing", err)
        self.assertIn(img + ": the image and its block are %d bytes" % len(data), err)
        code, err = run("pack", self.src, img, "--max", len(data) - 100)
        self.assertIn("100 bytes", err)

    def test_refused_inputs(self):
        os.symlink("a.txt", os.path.join(self.src, "link"))
        code, err = run("pack", self.src, self.path("s.romfs"))
        self.assertEqual(code, 1)
        self.assertIn("link", err)
        self.assertIn("dgx_romfs: ", err)

    def test_bad_name_bytes(self):
        os.makedirs(self.path("b"))
        with open(os.path.join(os.fsencode(self.path("b")), b"\xff\xfe"), "wb") as f:
            f.write(b"x")
        code, err = run("pack", self.path("b"), self.path("b.romfs"))
        self.assertEqual(code, 1)
        self.assertIn("UTF-8", err)

    def test_hidden_files_taken(self):
        with open(os.path.join(self.src, ".gitkeep"), "wb") as f:
            f.write(b"")
        self.assertIn(".gitkeep", dgx_romfs.read(self.pack()).files)

    def test_unchanged_not_rewritten(self):
        self.pack()
        img = self.path("out.romfs")
        os.utime(img, (1, 1))
        self.pack()
        self.assertEqual(os.stat(img).st_mtime, 1)


class Add(Base):
    def test_add_and_no_dir(self):
        file = self.path("x.dgxi")
        with open(file, "wb") as f:
            f.write(b"picture")
        img = self.path("p.romfs")
        code, err = run("pack", "-", img, "--add", "pictures/x.dgxi=" + file)
        self.assertEqual(code, 0, err)
        with open(img, "rb") as f:
            image = dgx_romfs.read(f.read())
        self.assertEqual(image.dirs, ["pictures"])
        self.assertEqual(image.files["pictures/x.dgxi"][1], b"picture")

    def test_add_to_directory_and_clash(self):
        file = self.path("x")
        with open(file, "wb") as f:
            f.write(b"1")
        data = self.pack("--add", "d/new=" + file)
        self.assertEqual(dgx_romfs.read(data).files["d/new"][1], b"1")
        code, err = run("pack", self.src, self.path("c.romfs"), "--add", "a.txt=" + file)
        self.assertEqual(code, 1)
        self.assertIn("a.txt", err)
        code, err = run("pack", self.src, self.path("c.romfs"), "--add", "nofile")
        self.assertEqual(code, 1)

    def test_bad_paths(self):
        for path in ("/x", "x/", "a//b", "./x", "../x", "a/./b"):
            with self.assertRaises(dgx_romfs.RomfsError, msg=path):
                dgx_romfs.pack([(path, b"")], "v", None, 16)
        with self.assertRaises(dgx_romfs.RomfsError):
            dgx_romfs.pack([("a", b""), ("a", b"")], "v", None, 16)
        with self.assertRaises(dgx_romfs.RomfsError):
            dgx_romfs.pack([("a", b""), ("a/b", b"")], "v", None, 16)

    def test_arguments_not_utf8(self):
        file = self.path("x")
        with open(file, "wb") as f:
            f.write(b"1")
        for extra in (("--add", "\udcff=" + file), ("--version", "\udcff"), ("--volume", "\udcff")):
            code, err = run("pack", "-", self.path("u.romfs"), *extra)
            self.assertEqual(code, 1, extra[0])
            self.assertRegex(err, r"^dgx_romfs: .*UTF-8", extra[0])

    def test_directory_named_after_its_files(self):
        a = dgx_romfs.pack([("a/b", b""), ("a", None)], "v", None, 16)
        self.assertEqual(a, dgx_romfs.pack([("a", None), ("a/b", b"")], "v", None, 16))
        with self.assertRaisesRegex(dgx_romfs.RomfsError, "twice"):
            dgx_romfs.pack([("a", None), ("a", None)], "v", None, 16)
        with self.assertRaisesRegex(dgx_romfs.RomfsError, "file and a directory"):
            dgx_romfs.pack([("a/b", b""), ("a", b"")], "v", None, 16)

    def test_usage(self):
        self.assertEqual(run()[0], 2)
        self.assertEqual(run("pack")[0], 2)
        self.assertEqual(run("pack", "-", "x", "--bogus")[0], 2)


class Lists(Base):
    """--list KIND:PARTITION:LISTFILE, the files of the needs, a line "<name> <file> [<partition>]" each"""

    def write(self, name, data):
        path = self.path(name)
        os.makedirs(os.path.dirname(path), exist_ok=True)
        with open(path, "wb") as f:
            f.write(data)
        return path

    def lists(self):
        self.write("needs/icon.dgxi", b"picture")
        self.write("needs/logo.dgxi", b"embedded")
        self.write("needs/far.dgxi", b"other")
        self.write("needs/menu.dgxt", b"module")
        self.write("needs/Small9.dgxf", b"font")
        return (self.write("needs/images.txt", b"icon icon.dgxi res\nlogo logo.dgxi\nfar far.dgxi other\n"),
                self.write("needs/tcl.txt", b"menu menu.dgxt res\n"),
                self.write("needs/fonts.txt", b"Small9 Small9.dgxf res\ndigits Small9.dgxf res\nbig Big.dgxf\n"))

    def packed(self, src, *args):
        out = self.path("p.romfs")
        code, err = run("pack", src, out, *args)
        self.assertEqual(code, 0, err)
        with open(out, "rb") as f:
            return dgx_romfs.read(f.read(), strict=True)

    def test_files_of_a_partition(self):
        images, tcl, fonts = self.lists()
        image = self.packed("-", "--list", "pictures:res:" + images, "--list", "tcl:res:" + tcl,
                            "--list", "fonts:res:" + fonts)
        self.assertEqual({p: d for p, (_, d) in image.files.items()},
                         {"pictures/icon.dgxi": b"picture", "tcl/menu.dgxt": b"module", "fonts/Small9.dgxf": b"font"})
        image = self.packed("-", "--list", "pictures:other:" + images, "--list", "tcl:other:" + tcl)
        self.assertEqual(list(image.files), ["pictures/far.dgxi"])
        # no line of the partition: a pack of no files, and no empty directory
        image = self.packed("-", "--list", "pictures:none:" + images)
        self.assertEqual((image.files, image.dirs), ({}, []))

    def test_beside_the_directory(self):
        images, _, _ = self.lists()
        self.write("res/pictures/mine.dgxi", b"mine")
        self.write("res/hello.txt", b"hello")
        image = self.packed(self.path("res"), "--list", "pictures:res:" + images)
        self.assertEqual(sorted(image.files), ["hello.txt", "pictures/icon.dgxi", "pictures/mine.dgxi"])

    def refused(self, src, *args):
        code, err = run("pack", src, self.path("c.romfs"), *args)
        self.assertEqual(code, 1, err)
        self.assertFalse(os.path.exists(self.path("c.romfs")))
        return err

    def test_collision_with_the_directory(self):
        images, _, _ = self.lists()
        for name, make in (("file", lambda: self.write("file/pictures/icon.dgxi", b"mine")),
                           ("dir", lambda: os.makedirs(self.path("dir/pictures/icon.dgxi"))),
                           ("parent", lambda: self.write("parent/pictures", b"mine"))):
            make()
            err = self.refused(self.path(name), "--list", "pictures:res:" + images)
            taken = self.path(name, "pictures") if name == "parent" else self.path(name, "pictures", "icon.dgxi")
            for words in ("pictures/icon.dgxi", "need icon", taken):
                self.assertIn(words, err, name)
        # names are compared by their bytes, as the image keeps them
        self.write("case/pictures/Icon.dgxi", b"mine")
        image = self.packed(self.path("case"), "--list", "pictures:res:" + images)
        self.assertEqual(sorted(image.files), ["pictures/Icon.dgxi", "pictures/icon.dgxi"])

    def test_refused_lists(self):
        images, _, _ = self.lists()
        for spec in ("pictures:" + images, "movies:res:" + images, "pictures::" + images, images):
            self.assertIn("--list", self.refused("-", "--list", spec), spec)
        self.assertIn("none.txt", self.refused("-", "--list", "pictures:res:" + self.path("none.txt")))
        gone = self.write("needs/gone.txt", b"gone gone.dgxi res\n")
        self.assertIn("gone.dgxi", self.refused("-", "--list", "pictures:res:" + gone))


def can_mount():
    """root, and romfs in the kernel or as a module that can be loaded"""
    if os.geteuid() != 0 or not shutil.which("mount"):
        return False
    with open("/proc/filesystems") as f:
        if "romfs" in f.read().split():
            return True
    return bool(shutil.which("modprobe")) and subprocess.run(["modprobe", "-n", "romfs"],
                                                             capture_output=True).returncode == 0


class Mount(unittest.TestCase):
    @unittest.skipUnless(can_mount(), "needs root and romfs in the kernel")
    def test_linux_mount(self):
        tmp = tempfile.mkdtemp(prefix="romfs-mount-")
        self.addCleanup(shutil.rmtree, tmp, True)
        src = os.path.join(tmp, "src")
        os.makedirs(os.path.join(src, "d", "e"))
        with open(os.path.join(src, "d", "b.bin"), "wb") as f:
            f.write(bytes(range(200)))
        with open(os.path.join(src, "пример.txt"), "wb") as f:
            f.write(b"x")
        img, mnt = os.path.join(tmp, "i.romfs"), os.path.join(tmp, "mnt")
        os.makedirs(mnt)
        self.assertEqual(run("pack", src, img, "--align", 64)[0], 0)
        done = subprocess.run(["mount", "-t", "romfs", "-o", "loop,ro", img, mnt], capture_output=True, text=True,
                              env=dict(os.environ, LC_ALL="C"))
        if done.returncode and "unknown filesystem type" in done.stderr:
            self.skipTest("no romfs in the kernel")
        self.assertEqual(done.returncode, 0, done.stderr)
        try:
            self.assertEqual(tree(mnt), tree(src))
        finally:
            subprocess.run(["umount", mnt], check=True)


class SizeNotRounded(Base):
    """images laid out as genromfs does it: genromfs itself is not needed"""
    def written(self, image):
        path = self.path("g.romfs")
        with open(path, "wb") as f:
            f.write(image)
        return path

    def test_list_and_extract(self):
        for order in (sorted, lambda names, key: sorted(names, key=key, reverse=True)):
            data = genromfs_image(self.src, order)
            self.assertNotEqual(be(data, 8) % 1024, 0)
            self.assertEqual(len(data) % 1024, 0)
            path, out = self.written(data), self.path("out")
            code, listed = run_out("list", path)
            self.assertEqual(code, 0)
            paths = [line.split(" ", 2)[-1] for line in listed.splitlines()]
            self.assertEqual(set(paths), {"a.txt", "empty", "d/", "d/b.bin", "d/e/", "пример.txt"})
            self.assertEqual(paths.index("a.txt") < paths.index("empty"), order is sorted)
            code, err = run("extract", path, out)
            self.assertEqual(code, 0, err)
            self.assertEqual(tree(out), tree(self.src))
            shutil.rmtree(out)

    def test_check(self):
        data = genromfs_image(self.src)
        size = be(data, 8)
        for image in (data, data[:size], data[:size + 1]):
            self.assertEqual(run("check", self.written(image)), (0, ""))
        for image in (data + b"\0", data + b"\xff" * 100, data[:-1] + b"\1", data[:size] + b"dgx" + data[size + 3:]):
            code, err = run("check", self.written(image))
            self.assertEqual(code, 1)
            self.assertIn("not a block", err)
        self.assertEqual(run("check", self.written(data[:size - 1]))[0], 1)

    def test_nothing_in_it(self):
        empty = self.path("nothing")
        os.makedirs(empty)
        data = genromfs_image(empty)
        self.assertEqual(be(data, 8), 96)  # the sum of the first bytes ends with the image
        self.assertEqual(run("check", self.written(data)), (0, ""))
        self.assertEqual(run_out("list", self.path("g.romfs")), (0, ""))

    def test_block_after_it(self):
        """an image with a block is the packer's, whose size is a multiple of 1024"""
        data = genromfs_image(self.src)
        head = data[:be(data, 8)] + b"dgxromfs" + struct.pack(">IHHI", 24, 2, 4, 16)
        data = head + struct.pack(">I", zlib.crc32(head))
        self.assertEqual(dgx_romfs.read(data).align, 16)
        code, err = run("check", self.written(data))
        self.assertEqual(code, 1)
        self.assertIn("multiple of 1024", err)


class Genromfs(unittest.TestCase):
    @unittest.skipUnless(shutil.which("genromfs"), "needs genromfs")
    def test_genromfs(self):
        tmp = tempfile.mkdtemp(prefix="romfs-gen-")
        self.addCleanup(shutil.rmtree, tmp, True)
        src = os.path.join(tmp, "src")
        os.makedirs(os.path.join(src, "d", "e"))
        for name, data in (("a.txt", b"abc"), ("empty", b""), ("d/b.bin", bytes(range(100)))):
            with open(os.path.join(src, name), "wb") as f:
                f.write(data)
        img = os.path.join(tmp, "g.romfs")
        subprocess.run(["genromfs", "-f", img, "-d", src, "-a", "16"], check=True)
        with open(img, "rb") as f:
            image = dgx_romfs.read(f.read())
        files, dirs = tree(src)
        self.assertEqual({p: d for p, (_, d) in image.files.items()}, files)
        self.assertEqual(set(image.dirs), dirs)
        self.assertIsNone(image.version)


if __name__ == "__main__":
    unittest.main()
