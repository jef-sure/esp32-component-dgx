#!/usr/bin/env python3
"""Tests of tools/dgx_kit.py and tools/dgx_pack.py: the kit for making packs without ESP-IDF, put together as a build of
a firmware does it, unpacked elsewhere and used with nothing of that build around. They need a C compiler of the computer,
as the kit does; the font made from a face needs FreeType and DejaVu Sans besides and is left out without them."""
import concurrent.futures
import json
import os
import re
import shutil
import stat
import struct
import subprocess
import sys
import tempfile
import unittest
import zipfile
import zlib

HERE = os.path.dirname(os.path.abspath(__file__))
DGX = os.path.abspath(os.path.join(HERE, "..", ".."))
TOOLS = os.path.join(DGX, "tools")
sys.path.insert(0, TOOLS)
import dgx_romfs  # noqa: E402

COMMANDS = [os.path.join(DGX, "src", "tcl", "draw", f) for f in ("dgx_draw.tcmd", "dgx_image.tcmd", "dgx_romfs.tcmd")]
BARE = {"PATH": "/usr/bin:/bin", "HOME": "/nonexistent"}  # nothing of a shell with ESP-IDF
# a face by its name, and one the rules of the program pick
FACE = "need body\nsize 18px\nbits 4\npostscript DejaVuSans\nletters 0123\nneed picked\nsize 14px\nfamily DejaVu Sans\nletters 01\n"


def write(path, data):
    os.makedirs(os.path.dirname(path), exist_ok=True)
    with open(path, "wb") as f:
        f.write(data.encode("utf-8") if isinstance(data, str) else data)


def read(path):
    with open(path, "rb") as f:
        return f.read()


def png():
    chunk = lambda kind, data: struct.pack(">I", len(data)) + kind + data + struct.pack(">I", zlib.crc32(kind + data))
    return (b"\x89PNG\r\n\x1a\n" + chunk(b"IHDR", struct.pack(">IIBBBBB", 2, 2, 8, 6, 0, 0, 0))
            + chunk(b"IDAT", zlib.compress(b"\0" + b"\xff" * 8 + b"\0" + b"\0" * 8)) + chunk(b"IEND", b""))


def run(*command, cwd=None, env=None):
    done = subprocess.run([str(c) for c in command], capture_output=True, text=True, cwd=cwd, env=env)
    return done.returncode, done.stdout, done.stderr


def files_of(folder):
    out = {}
    for base, _, names in os.walk(folder):
        for n in names:
            path = os.path.join(base, n)
            out[os.path.relpath(path, folder).replace(os.sep, "/")] = path
    return out


def has_face():
    try:
        return "DejaVuSans" in run("fc-list", ":postscriptname=DejaVuSans", "--format", "%{postscriptname}\n")[1].split() \
            and run("pkg-config", "--exists", "freetype2")[0] == 0
    except OSError:
        return False


class Kit(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        cls.work = tempfile.mkdtemp(prefix="dgx-kit-")
        cls.face = has_face()
        if not cls.face:
            print("test_kit.py: no FreeType or DejaVu Sans: the font made from a face is left out")
        cls.pack = os.path.join(cls.work, "author", "pack")
        cls.sample(cls.pack)
        # the pack a build of the firmware makes of the same folder, by the same tools
        cls.image = os.path.join(cls.work, "author", "res.romfs")
        cls.compiler = os.path.join(cls.work, "author", "dgx_tclc")
        cls.library = os.path.join(cls.work, "author", "greet.dgxt")
        cls.constants = os.path.join(cls.work, "author", "sizes.tcmd")
        write(cls.constants, "const gap 7\n")
        code, out, err = run(sys.executable, os.path.join(TOOLS, "dgx_tclc_build.py"), DGX, cls.compiler)
        assert code == 0, err
        cls.rules = os.path.join(cls.work, "author", "fonts.rules")
        write(cls.rules, "source system\nsource dir %s  # fonts of the program\nallow \"DejaVu Sans\" 8..\ndeny \"DejaVu Serif*\"\n" % cls.work)
        write(os.path.join(cls.work, "author", "greet.tcl"), "proc greet {who} {return \"hello $who\"}\n")
        code, out, err = run(cls.compiler, "-L", "-o", cls.library, "greet.tcl", cwd=os.path.join(cls.work, "author"))
        assert code == 0, err
        cls.parts = cls.by_the_tools(cls.pack)
        # two kits at once: the second for the bytes to be compared
        cls.description = cls.describe("description.txt")
        cls.zip = os.path.join(cls.work, "out", "panel43-2-kit.zip")
        os.makedirs(os.path.dirname(cls.zip))
        cls.again = os.path.join(cls.work, "again.zip")
        making = [subprocess.Popen([sys.executable, os.path.join(TOOLS, "dgx_kit.py"), cls.description, z], stdout=subprocess.PIPE,
                                   stderr=subprocess.STDOUT, text=True) for z in (cls.zip, cls.again)]
        told = [p.communicate()[0] for p in making]
        assert all(p.returncode == 0 for p in making), told
        cls.told = told[0]

    @classmethod
    def tearDownClass(cls):
        shutil.rmtree(cls.work, ignore_errors=True)

    @classmethod
    def sample(cls, folder):
        write(os.path.join(folder, "main.tcl"), "puts [greet [double 2]]\ndgx fill &screen 0\nset x $gap\n"
                                                "set icon [romfs picture &res pictures/icon.dgxi]\n")
        write(os.path.join(folder, "a_library.tcl"), "proc double {x} {return [expr {$x * 2}]}\n")
        write(os.path.join(folder, "images.needs"), "icon PNG icon.png BITS 4 MASK\n")
        write(os.path.join(folder, "icon.png"), png())
        write(os.path.join(folder, "fonts.needs"), "need small\nromfs res\ndgx GLCD5x7\nletters abc\nneed own\nfile Own.c\nletters abc\n"
              + (FACE if cls.face else ""))
        write(os.path.join(folder, "Own.c"), read(os.path.join(DGX, "src", "fonts", "GLCD5x7.c")).replace(b"GLCD5x7", b"Own"))
        write(os.path.join(folder, "files", "texts", "hello.txt"), "hello\n")
        write(os.path.join(folder, "files", ".keep"), "of the pack, as all in files/\n")
        write(os.path.join(folder, ".hidden"), "not for the kit\n")

    @classmethod
    def by_the_tools(cls, folder):
        """{path in the pack: bytes} as the tools of DGX make the files of the folder, and cls.image packed of them"""
        out = os.path.join(cls.work, "author", "made")
        args = [a for c in COMMANDS for a in ("-c", c)] + ["-m", cls.library, "-c", cls.constants]
        steps = [([cls.compiler, *args, "-o", os.path.join(out, "main.dgxt"), "pack/a_library.tcl", "pack/main.tcl"], os.path.dirname(folder)),
                 ([sys.executable, os.path.join(TOOLS, "dgx_images.py"), "build", "images.needs", os.path.join(out, "images"), "--no-assets"], folder),
                 ([sys.executable, os.path.join(DGX, "font2c", "dgx_fonts.py"), "build", "fonts.needs", os.path.join(out, "fonts"), "--romfs", "res",
                  "--rules", cls.rules], folder)]
        os.makedirs(out)
        for command, cwd in steps:
            code, _, err = run(*command, cwd=cwd)
            assert code == 0, err
        parts = {"tcl/main.dgxt": read(os.path.join(out, "main.dgxt")), "pictures/icon.dgxi": read(os.path.join(out, "images", "icon.dgxi")),
                 "texts/hello.txt": b"hello\n", ".keep": b"of the pack, as all in files/\n"}
        for f in os.listdir(os.path.join(out, "fonts", "pack")):
            parts["fonts/" + f] = read(os.path.join(out, "fonts", "pack", f))
        write(cls.image, dgx_romfs.pack(list(parts.items()), "res", None, 64, True, ("panel43", 2)))
        return parts

    @classmethod
    def describe(cls, name, **other):
        words = {"dgx": DGX, "program": "panel43 2", "partition": "res", "offset": "0x190000", "size": "2097152", "encrypted": "0", "chip": "esp32s3",
                 "volume": "res", "align": "64", "pack": cls.pack, "image": cls.image, "names": "0", "library": cls.library, "constants": cls.constants, "rules": cls.rules}
        words.update(other)
        path = os.path.join(cls.work, name)
        write(path, "# a comment\n" + "".join(f"{k} {v}\n" for k, v in words.items() if v is not None)
              + "".join(f"commands {c}\n" for c in COMMANDS) + "board pixels 480 272\nboard mm 95.04 53.86\nscale fit 240 136\n")
        return path

    def setUp(self):
        self.dir = tempfile.mkdtemp(prefix="dgx-pack-", dir=self.work)
        subprocess.run([sys.executable, "-m", "zipfile", "-e", self.zip, self.dir], check=True)  # which drops the right to execute
        self.kit = os.path.join(self.dir, "panel43-2-kit")

    def make(self, folder=None, *options, cwd=None, env=BARE):
        return run(sys.executable, os.path.join(self.kit, "dgx_pack.py"), folder or "pack", *options, cwd=cwd or self.kit, env=env)

    def pack_of(self, path):
        return dgx_romfs.read(read(path), strict=True)

    def test_pack(self):
        code, out, err = self.make(None, "--version", "1.1")
        self.assertEqual(code, 0, err)
        image = self.pack_of(os.path.join(self.kit, "res.rom"))
        self.assertEqual({p: data for p, (_, data) in image.files.items()}, self.parts)
        self.assertEqual((image.volume, image.version, image.program, image.align), ("res", "1.1", ("panel43", 2), 64))
        size = os.path.getsize(os.path.join(self.kit, "res.rom"))
        self.assertIn(f"res.rom: {size} bytes of 2097152, version 1.1, for panel43 2\n", out)
        self.assertIn("esptool --chip esp32s3 write-flash 0x190000 res.rom\n", out)
        self.assertIn("GLCD5x7", read(os.path.join(self.kit, "fonts-used.txt")).decode())
        # the fonts of the pack are told beside it, and not of a pack that has none
        write(os.path.join(self.dir, "small", "main.tcl"), "puts 1\n")
        code, _, err = self.make(os.path.join(self.dir, "small"))
        self.assertEqual((code, os.path.exists(os.path.join(self.kit, "fonts-used.txt"))), (0, False), err)
        write(os.path.join(self.kit, "fonts-used.txt"), "a file of somebody else")
        self.assertEqual(self.make(os.path.join(self.dir, "small"))[0], 0)
        self.assertEqual(read(os.path.join(self.kit, "fonts-used.txt")), b"a file of somebody else")
        # without a version, elsewhere
        code, out, err = self.make(None, "-o", os.path.join(self.dir, "new pack.rom"))
        self.assertEqual(code, 0, err)
        self.assertIsNone(self.pack_of(os.path.join(self.dir, "new pack.rom")).version)
        self.assertIn("new pack.rom'\n", out)  # quoted for a shell

    def test_only_a_script(self):
        write(os.path.join(self.dir, "small", "main.tcl"), "puts 1\n")
        write(os.path.join(self.dir, "small", "._main.tcl"), b"\0\5\x16\7 a file of macOS beside main.tcl")
        write(os.path.join(self.dir, "small", "fonts.needs"), "# no font yet\n\nscale 1.5\nrules own.rules\n")
        write(os.path.join(self.dir, "small", "images.needs"), "# no picture yet\n")
        code, _, err = self.make(os.path.join(self.dir, "small"))
        self.assertEqual(code, 0, err)
        self.assertEqual(list(self.pack_of(os.path.join(self.kit, "res.rom")).files), ["tcl/main.dgxt"])
        self.assertFalse(os.path.exists(os.path.join(self.kit, "fonts-used.txt")))

    def test_contents(self):
        have = files_of(self.kit)
        for path in ("dgx_pack.py", "README.md", "README-ru.md", "kit.json", "pack/main.tcl", "pack/files/texts/hello.txt", "bin/dgx_tclc",
                     "commands/00-dgx_draw.tcmd", "commands/02-dgx_romfs.tcmd", "commands/03-sizes.tcmd", "libraries/00-greet.dgxt",
                     "dgx/LICENSE", "dgx/tools/dgx_tclc.c", "dgx/src/tcl/dgx_tcl_priv.h", "dgx/src/fonts/GLCD5x7.c", "dgx/src/fonts/GLCD5x7.dgxf",
                     "dgx/src/fonts/README.md", "dgx/src/fonts/licenses/OFL-1.1.txt", "licenses/LGPL-2.1.txt", "licenses/libraries.txt", "fonts.rules", "dgx/src/fonts/DroidSansRegular9.patch.json"):
            self.assertIn(path, have)
        self.assertEqual("bin/font2c" in have, self.face)
        self.assertNotIn("pack/.hidden", have)
        self.assertEqual([p for p in have if "__pycache__" in p or p.endswith(".pyc")], [])
        kit = json.loads(read(have["kit.json"]))
        self.assertEqual({k: kit[k] for k in ("program", "number", "partition", "offset", "size", "encrypted", "chip", "volume", "align", "names")},
                         {"program": "panel43", "number": 2, "partition": "res", "offset": 0x190000, "size": 2097152, "encrypted": False, "chip": "esp32s3",
                          "volume": "res", "align": 64, "names": False})
        self.assertEqual((kit["scale"], kit["pixels"], kit["mm"]), ("fit 240 136", ["480", "272"], ["95.04", "53.86"]))
        version = re.search(r"^version: *[\"']?([^\"'\s]+)", read(os.path.join(DGX, "idf_component.yml")).decode(), re.M).group(1)
        self.assertEqual(kit["dgx"], version)
        for path, file in have.items():  # nothing of the computer it was made on
            data = read(file)
            for folder in (DGX, self.work):
                self.assertNotIn(folder.encode(), data, path)
            if path.startswith("README"):
                self.assertIn(b"panel43", data)
                self.assertNotRegex(data.decode(), "@[A-Z]+@")
        with zipfile.ZipFile(self.zip) as a, zipfile.ZipFile(self.again) as b:
            self.assertEqual(a.namelist(), b.namelist())
            for n in a.namelist():
                self.assertTrue(n.startswith("panel43-2-kit/"), n)
                if "/bin/" not in n:
                    self.assertEqual(a.read(n), b.read(n), n)
            self.assertTrue(a.getinfo("panel43-2-kit/bin/dgx_tclc").external_attr >> 16 & stat.S_IXUSR)

    def test_not_executable(self):
        # setUp() unpacked the kit without the right to execute
        self.assertFalse(os.access(os.path.join(self.kit, "bin", "dgx_tclc"), os.X_OK))
        before = read(os.path.join(self.kit, "bin", "dgx_tclc"))
        code, _, err = self.make()
        self.assertEqual(code, 0, err)
        self.assertEqual(read(os.path.join(self.kit, "bin", "dgx_tclc")), before)

    def test_foreign_program(self):
        program = os.path.join(self.kit, "bin", "dgx_tclc")
        write(program, b"not a program")
        empty = os.path.join(self.dir, "empty")
        os.makedirs(empty)
        code, _, err = self.make(env=dict(BARE, PATH=empty))
        self.assertEqual(code, 1)
        self.assertIn("no cc on PATH", err)
        self.assertEqual(read(program), b"not a program")
        code, out, err = self.make()
        self.assertEqual(code, 0, err)
        self.assertIn("bin/dgx_tclc does not run on this computer", out)
        self.assertEqual({p: d for p, (_, d) in self.pack_of(os.path.join(self.kit, "res.rom")).files.items()}, self.parts)
        code, out, err = self.make()  # built once
        self.assertEqual((code, "does not run" in out), (0, False), err)

    def test_foreign_font2c(self):
        if not self.face:
            self.skipTest("no FreeType or DejaVu Sans")
        write(os.path.join(self.kit, "bin", "font2c"), b"not a program")
        code, _, err = self.make()
        self.assertEqual(code, 0, err)
        self.assertEqual(self.pack_of(os.path.join(self.kit, "res.rom")).files["fonts/body.dgxf"][1], self.parts["fonts/body.dgxf"])

    def test_failure_keeps_the_old_pack(self):
        write(os.path.join(self.kit, "pack", "main.tcl"), "dgx fill\n")
        code, _, err = self.make()
        self.assertEqual((code, err.splitlines()[-1]), (1, "dgx_pack: res.rom is not written"))
        self.assertFalse(os.path.exists(os.path.join(self.kit, "res.rom")))
        write(os.path.join(self.kit, "res.rom"), b"of before")
        code, _, err = self.make()
        self.assertEqual((code, err.splitlines()[-1]), (1, "dgx_pack: res.rom is not written; the one there is of an earlier run"))
        self.assertEqual(read(os.path.join(self.kit, "res.rom")), b"of before")
        # the pack is right, and the list of its fonts cannot be written beside it
        write(os.path.join(self.kit, "pack", "main.tcl"), "puts 1\n")
        os.makedirs(os.path.join(self.kit, "fonts-used.txt"))
        code, _, err = self.make()
        self.assertEqual((code, err.splitlines()[-1]), (1, "dgx_pack: res.rom is not written; the one there is of an earlier run"))
        self.assertIn("fonts-used.txt", err)
        self.assertEqual(read(os.path.join(self.kit, "res.rom")), b"of before")
        code, _, err = self.make(None, "-o", self.dir)
        self.assertEqual((code, err.splitlines()), (1, ["dgx_pack: %s is a folder; -o takes the name of a file" % self.dir,
                                                        "dgx_pack: %s is not written" % self.dir]))
        self.assertEqual([f for f in list(files_of(self.dir)) + os.listdir(os.path.dirname(self.dir)) if f.endswith(".new")], [])

    def test_where_nothing_runs(self):
        """The kit on a disk mounted without the right to execute, as a call of a program there fails."""
        shim = os.path.join(self.dir, "shim.py")
        write(shim, "import runpy, subprocess, sys\nrun, kit = subprocess.run, sys.argv[1]\n"
                    "def refusing(command, *more, **words):\n"
                    "    if command[0].startswith(kit): raise PermissionError(13, 'Permission denied', command[0])\n"
                    "    return run(command, *more, **words)\n"
                    "subprocess.run = refusing\nsys.argv = sys.argv[2:]\nrunpy.run_path(sys.argv[0], run_name='__main__')\n")
        command = (sys.executable, shim, self.kit, os.path.join(self.kit, "dgx_pack.py"), "pack")
        code, out, err = run(*command, cwd=self.kit, env=BARE)
        self.assertEqual((code, "does not run" in out), (0, False), err)
        self.assertEqual({p: d for p, (_, d) in self.pack_of(os.path.join(self.kit, "res.rom")).files.items()}, self.parts)
        write(os.path.join(self.kit, "bin", "dgx_tclc"), b"not a program")
        code, out, err = run(*command, cwd=self.kit, env=BARE)
        self.assertEqual((code, "does not run" in out), (0, True), err)
        code, out, err = run(*command, cwd=self.kit, env=BARE)
        self.assertEqual((code, "does not run" in out), (0, False), err)

    def test_quoted(self):
        sys.path.insert(0, TOOLS)
        import dgx_pack
        self.assertEqual([dgx_pack.quoted(n, False) for n in ("res.rom", "a b.rom")], ["res.rom", "'a b.rom'"])
        self.assertEqual([dgx_pack.quoted(n, True) for n in ("res.rom", "out\\res.rom", "a b.rom")], ["res.rom", "out\\res.rom", '"a b.rom"'])

    def test_folder_names(self):
        folder = os.path.join(self.dir, "мой пакет")
        os.rename(os.path.join(self.kit, "pack"), folder)
        made = []
        for cwd, name in ((self.dir, "мой пакет"), (self.dir, "мой пакет/"), ("/", folder), (folder, ".")):
            out = os.path.join(self.dir, "%d.rom" % len(made))
            code, _, err = self.make(name, "-o", out, cwd=cwd)
            self.assertEqual(code, 0, err)
            made.append(read(out))
        self.assertEqual(made.count(made[0]), len(made))
        module = self.pack_of(out).files["tcl/main.dgxt"][1]
        self.assertIn("мой пакет/main.tcl".encode(), module)
        self.assertNotIn(self.dir.encode(), module)

    def refused(self, *texts):
        code, _, err = self.make()
        self.assertEqual(code, 1, err)
        for text in texts:
            self.assertIn(text, err)
        self.assertNotIn("Traceback", err)
        self.assertFalse(os.path.exists(os.path.join(self.kit, "res.rom")))

    def test_mistakes(self):
        pack = os.path.join(self.kit, "pack")
        good = {n: read(os.path.join(pack, n)) for n in ("main.tcl", "images.needs", "fonts.needs")}

        def case(name, text, *told):
            with self.subTest(name=name, text=text):
                write(os.path.join(pack, name), text)
                self.refused(*told)
            write(os.path.join(pack, name), good[name])

        case("main.tcl", "dgx fill &screen\n", 'pack/main.tcl:1: wrong # args: should be "dgx fill screen color"')
        case("main.tcl", "mqtt publish a b\n", 'pack/main.tcl:1: invalid command name "mqtt"')
        case("images.needs", "icon PNG gone.png\n", "images.needs:1", "gone.png does not exist")
        case("images.needs", "icon PNG icon.png ROMFS other\n", "icon", "the partition other", "the program has one pack, res")
        case("fonts.needs", "need small\nromfs other\ndgx GLCD5x7\n", "small", "the partition other", "the program has one pack, res")
        case("fonts.needs", "need body\nsize 12px\npostscript NoSuchFace-Regular\nletters abc\n", "fonts.needs:3", "NoSuchFace-Regular")
        if self.face:
            case("fonts.needs", "need body\nsize 12px\npostscript DejaVuSerif\nletters abc\n", "fonts.needs:1", "fonts.rules:4 denies it")
        # the rules a folder names itself, in place of those of the kit
        write(os.path.join(pack, "own.rules"), 'source system\ndeny "GLCD*"\n')
        case("fonts.needs", "rules own.rules\nneed small\ndgx GLCD5x7\nletters abc\n", "fonts.needs:2", "own.rules:2 denies it")
        os.remove(os.path.join(pack, "main.tcl"))
        self.refused("no main.tcl in pack")
        write(os.path.join(pack, "main.tcl"), good["main.tcl"])
        with open(os.path.join(pack, "files", "big.bin"), "wb") as f:
            f.truncate(2097152)
        self.refused("res.rom: the image and its block are", "the partition 2097152")

    def test_command_line(self):
        for args in ((), ("pack", "more"), ("pack", "--fast"), ("pack", "-o"), ("nowhere",)):
            code, _, err = run(sys.executable, os.path.join(self.kit, "dgx_pack.py"), *args, cwd=self.kit, env=BARE)
            self.assertEqual(code, 2, (args, err))
            self.assertNotIn("Traceback", err)
        os.remove(os.path.join(self.kit, "kit.json"))
        code, _, err = self.make()
        self.assertEqual(code, 1)
        self.assertIn("kit.json", err)
        self.assertNotIn("Traceback", err)

    def test_kit_refuses(self):
        def refused(name, *told, **words):
            out = os.path.join(self.dir, name + ".zip")
            code, _, err = run(sys.executable, os.path.join(TOOLS, "dgx_kit.py"), self.describe(name, **words), out)
            self.assertEqual(code, 1, err)
            for text in told:
                self.assertIn(text, err)
            self.assertNotIn("Traceback", err)
            self.assertFalse(os.path.exists(out))
            return err

        # told before anything is built
        write(os.path.join(self.dir, "own.rules"), "source system\nsource list %s\n" % os.path.join(self.pack, "fonts.txt"))
        for n, (file, text, told) in enumerate((
                ("fonts.needs", "rules ../own.rules\nneed small\ndgx GLCD5x7\n", "own.rules:2"),
                ("images.needs", 'icon PNG "%s" BITS 4 MASK\n' % os.path.join(self.pack, "icon.png"), "images.needs:1"),
                ("fonts.needs", "need small\ndgx GLCD5x7\ntext %s\n" % os.path.join(self.pack, "main.tcl"), "fonts.needs:3"),
                ("fonts.needs", "rules %s\nneed small\ndgx GLCD5x7\n" % os.path.join(self.pack, "a.rules"), "fonts.needs:1"))):
            folder = os.path.join(self.dir, "absolute%d" % n)
            shutil.copytree(self.pack, folder)
            write(os.path.join(folder, file), text)
            refused("absolute", told, self.pack, "another computer", pack=folder)
        # files of needs that name one another are for dgx_images.py to refuse
        folder = os.path.join(self.dir, "round")
        shutil.copytree(self.pack, folder)
        write(os.path.join(folder, "images.needs"), "needs images.needs\n")
        refused("round", "images.needs", pack=folder)
        refused("no-pack", "no main.tcl", pack=os.path.join(self.dir, "nowhere"))
        # told by the kit when it makes the pack of its sample
        folder = os.path.join(self.dir, "wrong", "pack")
        shutil.copytree(self.pack, folder)
        write(os.path.join(folder, "main.tcl"), "dgx fill &screen\n")
        # a pack of the program with a file more, and with one less
        image = os.path.join(self.dir, "more.romfs")
        parts = dict(self.parts)
        parts["texts/more.txt"] = parts.pop("texts/hello.txt")
        write(image, dgx_romfs.pack(list(parts.items()), "res", None, 16))
        # and one whose picture is made in another way
        other = os.path.join(self.dir, "other.romfs")
        write(other, dgx_romfs.pack(list(dict(self.parts, **{"pictures/icon.dgxi": b"8 bits", "tcl/main.dgxt": b"a release build"}).items()), "res", None, 16))
        # each builds the programs of a kit first: all at once
        with concurrent.futures.ThreadPoolExecutor() as at_once:
            for told in (at_once.submit(refused, "wrong", "pack/main.tcl:1: wrong # args", "the kit makes no pack of " + folder, pack=folder),
                         at_once.submit(refused, "more", "texts/more.txt", "texts/hello.txt", self.pack, image=image),
                         at_once.submit(refused, "other", "pictures/icon.dgxi is not the same in both", self.pack, image=other)):
                self.assertNotIn("main.dgxt", told.result())
        # a kit of an earlier run
        old = os.path.join(self.dir, "old.zip")
        write(old, b"of before")
        code, _, err = run(sys.executable, os.path.join(TOOLS, "dgx_kit.py"), self.describe("again", pack=os.path.join(self.dir, "nowhere")), old)
        self.assertEqual((code, err.splitlines()[-1], read(old)), (1, "dgx_kit: %s is not written; the one there is of an earlier run" % old, b"of before"))


if __name__ == "__main__":
    unittest.main()
