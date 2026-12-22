#!/usr/bin/env python3
"""A directory packed into a romfs image, with a block of service fields after it, as DGX reads it from a partition.

    dgx_romfs.py pack DIR|- IMAGE [options]   DIR (or - for no directory) and the files added, written as IMAGE
    dgx_romfs.py list IMAGE                    the offset of its data, size and path of every file; every directory as path/
    dgx_romfs.py extract IMAGE DIR             the files of IMAGE written under DIR
    dgx_romfs.py check IMAGE                   both sums of romfs, the block and its CRC32, the order, the hard links
                                               and the alignment; after the image nothing but zeros up to a multiple of
                                               1024, or a whole block and any bytes

Options of pack:

    --volume NAME      the name of the volume, up to 31 bytes; "romfs" if not given
    --version V        the version of the pack, up to 63 bytes of UTF-8, written to the block; none if not given
    --program "NAME NUMBER"
                       the program the pack is made for, written to the block: a name of letters, digits and _ . + -,
                       up to 31, and a number from 0 to 4294967295; none if not given
    --align N          the data of every file lies at a multiple of N from the start of the image: a power of two,
                       16 to 4096; 16 if not given
    --max BYTES        the size of the partition: the image and its block must fit in it
    --add PATH=FILE    FILE put in the pack as PATH, whatever DIR has; more than once
    --list KIND:PARTITION:LISTFILE
                       the files of the needs of a build for the pack of PARTITION: of a list of lines
                       "<name> <file> [<partition>]", the file relative to the directory of the list, every file of a
                       line of that partition is put in the pack as KIND/<the name of the file>; KIND is pictures, tcl
                       or fonts, and a list is dgx_images-files.txt, dgx_tcl-files.txt or dgx_fonts-files.txt. A path
                       that DIR has too is refused; more than once
    --no-block         for tests of readers: no block after the image, as genromfs makes it, and so no version
                       and no program

The image is romfs as Linux mounts it (romfs.txt of genromfs, Documentation/filesystems/romfs.rst of the kernel), all
numbers big-endian. Every directory has "." and ".." first, then its entries by the bytes of their UTF-8 names. A file
has its data at a multiple of the alignment from the start of the image, a gap before its header if that takes one. The
image is padded to 1024 bytes and its size field says so. Times, owners and modes are not written, so the same files
make the same bytes.

Right after the image comes the block, the fields Linux does not look at:

    "dgxromfs"        8 bytes
    length            4, from "dgxromfs" to the CRC32 inclusive, a multiple of 4
    fields            tag 2 bytes, length of the value 2 bytes, the value padded with zeros to 4 bytes
    CRC32             4, of the image and the block before it, as zlib.crc32 makes it

Tag 1 is the version, UTF-8; tag 2 the alignment, 4 bytes; tag 3 the program the pack is made for, its number in 4 bytes
and its name after it. A reader skips a tag it does not know. An image without the block, as genromfs makes it, is read,
with no version and no CRC32 to check. The size field of genromfs ends with the
last file, and the zeros that pad the image to 1024 bytes follow it.

As a module:

    from dgx_romfs import pack, read, RomfsError
    data = pack([("pictures/x.dgxi", b"..."), ("empty", None)], "res", "1.4", 64)   # None is a directory
    image = read(data)           # image.volume, .version, .align, .program, .files {path: (offset, data)}, .dirs [path]

An error is a RomfsError with the words the command line prints. Python 3.8 or later, its own library.
"""
import os
import re
import stat
import struct
import sys
import zlib

MAGIC = b"-rom1fs-"
BLOCK_MAGIC = b"dgxromfs"
TAG_VERSION = 1
TAG_ALIGN = 2
TAG_PROGRAM = 3
HARD, DIR, FILE = 0, 1, 2
MAX_VOLUME = 31
MAX_VERSION = 63
MAX_PROGRAM = 31
MAX_PATH = 255
MAX_NAME = 127  # the most of a name Linux lists
ALIGN_MIN, ALIGN_MAX = 16, 4096
DEFAULT_VOLUME = "romfs"
PAD = 1024
MAX_SIZE = 0xFFFFFFFF
KINDS = ("pictures", "tcl", "fonts")  # of --list, and the directories of the pack their files go to


class RomfsError(Exception):
    pass


def _up(n, k):
    return (n + k - 1) // k * k


def _sum(data):
    return sum(struct.unpack(">%dI" % (len(data) // 4), data)) & 0xFFFFFFFF


def _check_align(align):
    if not isinstance(align, int) or align < ALIGN_MIN or align > ALIGN_MAX or align & (align - 1):
        raise RomfsError("align %s: a power of two from %d to %d" % (align, ALIGN_MIN, ALIGN_MAX))


def _utf8(what, text):
    """the bytes of text; an argument or a file name that is not UTF-8 is refused"""
    try:
        return text.encode("utf-8")
    except UnicodeEncodeError:
        raise RomfsError("%s %r is not UTF-8" % (what, text))


def _check_text(what, text, most):
    raw = _utf8(what, text)
    if len(raw) > most:
        raise RomfsError("%s of %d bytes: at most %d" % (what, len(raw), most))
    if b"\0" in raw:
        raise RomfsError("%s has a zero byte" % what)
    return raw


def _check_program(what, program):
    """the value of the field of a program, (name, number)"""
    name, number = program
    raw = _check_text(what + " name", name, MAX_PROGRAM)
    if not re.fullmatch(r"[A-Za-z0-9_.+-]+", name):
        raise RomfsError("%s %r: a name of letters, digits and _ . + - only" % (what, name))
    if not isinstance(number, int) or not 0 <= number <= 0xFFFFFFFF:
        raise RomfsError("%s %s: number %s is not from 0 to 4294967295" % (what, name, number))
    return struct.pack(">I", number) + raw


def _program_of(text):
    """(name, number) of the argument "NAME NUMBER" of --program"""
    words = text.split(" ")
    if len(words) != 2 or not all(words):
        raise RomfsError("program %r: a name and a number, with one space between them" % text)
    if not re.fullmatch(r"[0-9]+", words[1]):
        raise RomfsError("program %s: %r is not a number from 0 to 4294967295" % tuple(words))
    return words[0], int(words[1])


def _split(path):
    if not isinstance(path, str) or not path:
        raise RomfsError("an empty path")
    length = len(_utf8("path", path))
    if length > MAX_PATH:
        raise RomfsError("path %s... is %d bytes: at most %d" % (path[:20], length, MAX_PATH))
    parts = path.split("/")
    for part in parts:
        if part in ("", ".", ".."):
            raise RomfsError("path %r: no empty parts, no . or .., no / at the ends" % path)
        if "\0" in part:
            raise RomfsError("path %r has a zero byte" % path)
        raw = part.encode("utf-8")
        if len(raw) > MAX_NAME:
            raise RomfsError("name %s... of %s is %d bytes: at most %d" % (part[:20], path[:40], len(raw), MAX_NAME))
    return parts


class _Node:
    def __init__(self, data=None):
        self.data = data  # bytes of a file, None for a directory
        self.named = False  # given by itself, not only as a part of a longer path
        self.kids = {}


def _tree(entries):
    root = _Node()
    for path, data in entries:
        parts = _split(path)
        node = root
        for i, part in enumerate(parts):
            last = i == len(parts) - 1
            kid = node.kids.get(part)
            if kid is None:
                kid = node.kids[part] = _Node(None if not last or data is None else bytes(data))
            elif not last and kid.data is None:
                pass  # a directory on the way
            elif not (last and data is None and kid.data is None and not kid.named):
                same = last and (data is None) == (kid.data is None)
                what = "twice" if same else "as a file and a directory"
                raise RomfsError("%s is in the pack %s" % ("/".join(parts[:i + 1]), what))
            kid.named = kid.named or last
            node = kid
    return root


def pack(entries, volume, version, align, block=True, program=None):
    """the image of the entries, [(path, bytes or None for a directory)], and its block, if block is True; version
    may be None, and program, a name and a number"""
    _check_align(align)
    vol = _check_text("volume name", volume, MAX_VOLUME)
    ver = None if version is None else _check_text("version", version, MAX_VERSION)
    made_for = None if program is None else _check_program("program", program)
    root = _tree(entries)
    out = bytearray(MAGIC + bytes(8))
    out += vol + bytes(_up(len(vol) + 1, 16) - len(vol))
    root_off = len(out)
    headers = []  # (offset, length): to be given their sums when every pointer is set

    def header(kind, spec, size, name, data=b""):
        """the header of an entry at the end of out, its data after it; the offset of the header"""
        raw = name.encode("utf-8")
        head = 16 + _up(len(raw) + 1, 16)
        off = len(out)
        if kind == FILE and (off + head) % align:
            off += align - (off + head) % align
            out.extend(bytes(off - len(out)))
        out.extend(struct.pack(">IIII", kind, spec, size, 0))
        out.extend(raw + bytes(head - 16 - len(raw)))
        headers.append((off, head))
        if kind == FILE:
            out.extend(data + bytes(_up(len(data), 16) - len(data)))
        return off

    def link(prev, off):
        """the entry before points to the header at off"""
        if prev is not None:
            kind = struct.unpack_from(">I", out, prev)[0] & 7
            struct.pack_into(">I", out, prev, off | kind)

    def entries_of(node, own, parent, top=False):
        prev = None
        todo = [(".", own), ("..", parent)] + [(n, node.kids[n]) for n in sorted(node.kids, key=lambda n: n.encode("utf-8"))]
        for name, what in todo:
            if isinstance(what, int):
                # Linux starts at the first header and follows hard links to a file or a directory: the "." of the
                # root is that directory, a header of type 1 pointing to itself
                off = header(DIR if top and name == "." else HARD, what, 0, name)
            elif what.data is None:
                off = _directory(name, what, parent=own)
            else:
                off = header(FILE, 0, len(what.data), name, what.data)
            link(prev, off)
            prev = off

    def _directory(name, node, parent):
        off = header(DIR, 0, 0, name)
        first = len(out)
        struct.pack_into(">I", out, off + 4, first)
        entries_of(node, off, parent)
        return off

    entries_of(root, root_off, root_off, True)
    out.extend(bytes(_up(len(out), PAD) - len(out)))
    if len(out) > MAX_SIZE:
        raise RomfsError("image of %d bytes: at most %d" % (len(out), MAX_SIZE))
    for off, length in headers:
        out[off + 12:off + 16] = bytes(4)
        out[off + 12:off + 16] = struct.pack(">I", -_sum(bytes(out[off:off + length])) & 0xFFFFFFFF)
    struct.pack_into(">I", out, 8, len(out))
    out[12:16] = bytes(4)
    struct.pack_into(">I", out, 12, -_sum(bytes(out[:min(512, len(out))])) & 0xFFFFFFFF)
    if not block:
        if ver is not None:
            raise RomfsError("an image without a block keeps no version")
        if made_for is not None:
            raise RomfsError("program %s: an image without a block keeps none" % program[0])
        return bytes(out)
    fields = b""
    if ver is not None:
        fields += struct.pack(">HH", TAG_VERSION, len(ver)) + ver + bytes(_up(len(ver), 4) - len(ver))
    fields += struct.pack(">HHI", TAG_ALIGN, 4, align)
    if made_for is not None:
        fields += struct.pack(">HH", TAG_PROGRAM, len(made_for)) + made_for + bytes(_up(len(made_for), 4) - len(made_for))
    block = BLOCK_MAGIC + struct.pack(">I", 8 + 4 + len(fields) + 4) + fields
    image = bytes(out) + block
    return image + struct.pack(">I", zlib.crc32(image))


class Image:
    def __init__(self):
        self.volume = ""
        self.version = None  # None without the block, or without the field
        self.align = None  # the same
        self.program = None  # (name, number); the same
        self.size = 0  # the image, without the block
        self.files = {}  # path: (offset of the data, data)
        self.dirs = []  # paths, in image order
        self.entries = []  # (path, kind, offset of the data or of the header, size), in image order
        self.root_dot = False
        self.order_errors = []
        self.align_errors = []


def _name_at(data, off, size):
    end = data.find(b"\0", off, size)
    if end < 0:
        raise RomfsError("name at %d has no end" % off)
    return data[off:end]


def _read_block(image, size, img):
    """the block after the image, if the image has one: its CRC32 checked, its fields read into img, its length
    returned; 0 if there is none"""
    if image[size:size + 8] != BLOCK_MAGIC:
        return 0
    if len(image) < size + 16:
        raise RomfsError("the block after the image is cut short")
    length = struct.unpack_from(">I", image, size + 8)[0]
    if length < 16 or length % 4 or size + length > len(image):
        raise RomfsError("the block after the image says %d bytes, %d are there: cut short or damaged"
                         % (length, len(image) - size))
    end = size + length
    if zlib.crc32(image[:end - 4]) != struct.unpack_from(">I", image, end - 4)[0]:
        raise RomfsError("CRC32 of the image and its block is wrong")
    at = size + 12
    while at < end - 4:
        if at + 4 > end - 4:
            raise RomfsError("a field of the block is cut short")
        tag, n = struct.unpack_from(">HH", image, at)
        at += 4
        if at + _up(n, 4) > end - 4:
            raise RomfsError("field %d of the block is cut short" % tag)
        value = image[at:at + n]
        at += _up(n, 4)
        if tag == TAG_VERSION:
            try:
                img.version = value.decode("utf-8")
            except UnicodeDecodeError:
                raise RomfsError("version in the block is not UTF-8")
        elif tag == TAG_ALIGN:
            if n != 4:
                raise RomfsError("alignment in the block is %d bytes, not 4" % n)
            img.align = struct.unpack(">I", value)[0]
            try:
                _check_align(img.align)
            except RomfsError:
                raise RomfsError("alignment %d in the block is not a power of two from %d to %d"
                                 % (img.align, ALIGN_MIN, ALIGN_MAX))
        elif tag == TAG_PROGRAM:
            if n < 5:
                raise RomfsError("program in the block is %d bytes, too few for a number and a name" % n)
            try:
                img.program = (value[4:].decode("ascii"), struct.unpack(">I", value[:4])[0])
            except UnicodeDecodeError:
                raise RomfsError("program in the block has a name of other letters than of ASCII")
            _check_program("program in the block", img.program)
    return length


def read(image, strict=False):
    """an Image of the bytes. The sums of romfs and the CRC32 of the block, if there is one, are checked, and bytes
    that are not a block are passed over; strict refuses them right after the image, but for the zeros that pad it, and
    adds the order of the names, . and .. first and naming the right directories, the alignment the block tells and the
    size of an image with a block"""
    image = bytes(image)
    if len(image) < 32 or image[:8] != MAGIC:
        raise RomfsError("not a romfs image: no %s at the start" % MAGIC.decode())
    size = struct.unpack_from(">I", image, 8)[0]
    if size > len(image):
        raise RomfsError("the image is %d bytes, its header says %d: cut short" % (len(image), size))
    if size < 32:
        raise RomfsError("size %d in the header is too small for a volume" % size)
    if _sum(image[:min(512, size) & ~3]) != 0:
        raise RomfsError("sum of the volume header is wrong")
    img = Image()
    img.size = size
    name = _name_at(image, 16, size)
    try:
        img.volume = name.decode("utf-8")
    except UnicodeDecodeError:
        raise RomfsError("volume name is not UTF-8")
    root = 16 + _up(len(name) + 1, 16)
    if root + 16 > size:
        raise RomfsError("no entries after the volume name")
    length = _read_block(image, size, img)
    if strict and length and size % PAD:
        raise RomfsError("size %d in the header of an image with a block is not a multiple of %d" % (size, PAD))
    if strict and not length and (len(image) > _up(size, PAD) or any(image[size:])):
        raise RomfsError("%s after the image that are not a block: the block is damaged or cut short"
                         % _plural(len(image) - size))
    seen = set()

    def head_at(off):
        if off % 16 or off < root or off + 16 > size:
            raise RomfsError("header at %d is out of the image" % off)
        nxt, spec, length, _ = struct.unpack_from(">IIII", image, off)
        raw = _name_at(image, off + 16, size)
        hlen = 16 + _up(len(raw) + 1, 16)
        if off + hlen > size:
            raise RomfsError("header at %d is cut short" % off)
        if _sum(image[off:off + hlen]) != 0:
            raise RomfsError("sum of the header at %d is wrong" % off)
        try:
            text = raw.decode("utf-8")
        except UnicodeDecodeError:
            raise RomfsError("name of the header at %d is not UTF-8" % off)
        return nxt, spec, length, text, hlen

    def walk(off, prefix, own, parent):
        """the entries of the directory whose header is at own, from the one at off"""
        count, last = 0, None
        while True:
            if off in seen:
                raise RomfsError("header at %d is reached twice" % off)
            seen.add(off)
            nxt, spec, length, name, hlen = head_at(off)
            kind = nxt & 7
            here = prefix + name
            if kind == DIR and off == root and name == "." and spec == off:
                pass
            elif kind == HARD:
                if name not in (".", "..") or length:
                    raise RomfsError("%r at %d is a hard link, which only . and .. may be" % (here, off))
            else:
                if not name or name in (".", "..") or "/" in name:
                    raise RomfsError("name %r at %d is not allowed" % (name, off))
                key = name.encode("utf-8")
                if last is not None and key <= last:
                    img.order_errors.append(here)
                last = key
            if name not in (".", "..") and len(here.encode("utf-8")) > MAX_PATH:
                raise RomfsError("path %s... is longer than %d bytes" % (here[:20], MAX_PATH))
            if strict:
                if count < 2:
                    if name != (".", "..")[count]:
                        raise RomfsError("directory %r does not start with . and .." % prefix)
                    target = own if name == "." else parent
                    # the "." of the root is the header of the root itself
                    if not (off == root and name == ".") and (kind != HARD or spec != target):
                        raise RomfsError("%r at %d points to %d, not to the directory at %d" % (here, off, spec, target))
                elif kind == HARD:
                    raise RomfsError("%r at %d is a second hard link of its name" % (here, off))
            count += 1
            if kind == DIR and off == root and name == "." and spec == off:
                img.root_dot = True  # the root's own header: its entries are the ones after it
            elif kind == DIR:
                img.dirs.append(here)
                img.entries.append((here, DIR, off, 0))
                if spec <= off or spec % 16:
                    raise RomfsError("directory %r at %d points to %d" % (here, off, spec))
                walk(spec, here + "/", off, own)
            elif kind == FILE:
                data_off = off + hlen
                if data_off + length > size:
                    raise RomfsError("data of %r is out of the image" % here)
                img.files[here] = (data_off, image[data_off:data_off + length])
                img.entries.append((here, FILE, data_off, length))
                if img.align and data_off % img.align:
                    img.align_errors.append(here)
            elif kind != HARD:
                raise RomfsError("%r at %d is of type %d: only files and directories" % (here, off, kind))
            nxt &= ~15
            if not nxt:
                if strict and count < 2:
                    raise RomfsError("directory %r does not have both . and .." % prefix)
                return
            if nxt <= off:
                raise RomfsError("header at %d points back to %d" % (off, nxt))
            off = nxt

    walk(root, "", root, root)
    if strict:
        if not img.root_dot:
            raise RomfsError("the first header is not a directory: Linux cannot mount the image")
        if img.order_errors:
            raise RomfsError("names not in the order of their bytes: %s" % ", ".join(img.order_errors[:3]))
        if img.align_errors:
            raise RomfsError("data not at a multiple of %d: %s" % (img.align, ", ".join(img.align_errors[:3])))
    return img


def _write_if_changed(path, data):
    try:
        with open(path, "rb") as f:
            if f.read() == data:
                return
    except OSError:
        pass
    with open(path, "wb") as f:
        f.write(data)


def _from_disk(root):
    """[(path, bytes or None)] of the files and directories under root"""
    out = []

    def walk(base, prefix):
        for raw in os.listdir(os.fsencode(base)):
            full = os.path.join(base, os.fsdecode(raw))
            try:
                text = raw.decode("utf-8")
            except UnicodeDecodeError:
                raise RomfsError("%s: the name is not UTF-8" % full)
            mode = os.lstat(full).st_mode
            if stat.S_ISDIR(mode):
                out.append((prefix + text, None))
                walk(full, prefix + text + "/")
            elif stat.S_ISREG(mode):
                out.append((prefix + text, _read_file(full)))
            else:
                what = "a symbolic link" if stat.S_ISLNK(mode) else "neither a file nor a directory"
                raise RomfsError("%s is %s: only files and directories are packed" % (full, what))

    walk(root, "")
    return out


def _read_file(path):
    try:
        if not stat.S_ISREG(os.stat(path).st_mode):
            raise RomfsError("%s is not a file" % path)
        with open(path, "rb") as f:
            return f.read()
    except OSError as e:
        raise RomfsError("%s: %s" % (path, e.strerror))


def _number(name, text):
    try:
        return int(text, 0)
    except ValueError:
        raise RomfsError("%s %r is not a number" % (name, text))


def _plural(n):
    return "%d byte%s" % (n, "" if n == 1 else "s")


# The list of the files of the needs of a build, dgx_images-files.txt, dgx_fonts-files.txt or dgx_tcl-files.txt: a line
# "<name> <file> [<partition>]", the file relative to the directory of the list; a line with a partition is a file of the
# pack of that partition, put there as <kind>/<the name of the file>. tools/dgx_images.py and font2c/dgx_fonts.py write
# and read the lists by the functions below; project_include.cmake writes dgx_tcl-files.txt in the same form.

def list_line(name, file, partition=None):
    """the line of a list for the file of a need, with its end"""
    return "%s %s%s\n" % (name, file, " " + partition if partition else "")


def list_entries(text, directory):
    """[(name, file, partition or None)] of the lines of the text of a list that lies in directory"""
    out = []
    for line in text.splitlines():
        words = line.split()
        if len(words) in (2, 3):
            out.append((words[0], os.path.join(directory, words[1]), words[2] if len(words) == 3 else None))
    return out


def path_in_pack(kind, file):
    """where a pack has the file of a need: kind is one of KINDS"""
    return "%s/%s" % (kind, os.path.basename(file))


def _from_list(spec):
    """[(path in the pack, name of the need, file)] of the lines of the partition in the list of --list"""
    words = spec.split(":", 2)  # the file may have ":" of its own, as C:/ has
    if len(words) != 3 or words[0] not in KINDS or not words[1] or not words[2]:
        raise RomfsError("--list %s: KIND:PARTITION:LISTFILE, KIND one of %s" % (spec, ", ".join(KINDS)))
    kind, partition, listfile = words
    try:
        text = _read_file(listfile).decode("utf-8")
    except UnicodeDecodeError:
        raise RomfsError("--list %s: %s is not UTF-8" % (spec, listfile))
    base = os.path.dirname(os.path.abspath(listfile))
    return [(path_in_pack(kind, file), name, file) for name, file, of in list_entries(text, base) if of == partition]


def _listed_entries(src, entries, specs):
    """the entries of the lists of specs, none of them a path the directory src has, whose entries are entries"""
    disk = dict(entries)  # path: bytes of a file, None for a directory
    taken, out = {}, []
    for spec in specs:
        for path, need, file in _from_list(spec):
            directory = path.split("/")[0]
            if disk.get(directory) is not None:
                raise RomfsError("%s is a file, and the need %s goes into the pack as %s"
                                 % (os.path.join(src, directory), need, path))
            if path in disk:
                raise RomfsError("%s of the need %s is in the directory too: %s"
                                 % (path, need, os.path.join(src, *path.split("/"))))
            if taken.get(path) != file:  # one file needed twice is put in once; two files of a path are refused
                out.append((path, _read_file(file)))
                taken[path] = file
    return out


class _Usage(Exception):
    pass


def _pack_command(args):
    if len(args) < 2:
        raise _Usage()
    src, dest = args[0], args[1]
    opts = {"volume": DEFAULT_VOLUME, "version": None, "program": None, "align": ALIGN_MIN, "max": None}
    adds, lists, block = [], [], True
    rest = iter(args[2:])
    for arg in rest:
        if arg in ("--volume", "--version", "--program", "--align", "--max", "--add", "--list"):
            try:
                value = next(rest)
            except StopIteration:
                raise _Usage()
            if arg == "--add":
                adds.append(value)
            elif arg == "--list":
                lists.append(value)
            elif arg in ("--align", "--max"):
                opts[arg[2:]] = _number(arg[2:], value)
            elif arg == "--program":
                opts["program"] = _program_of(value)
            else:
                opts[arg[2:]] = value
        elif arg == "--no-block":
            block = False
        else:
            raise _Usage()
    entries = [] if src == "-" else _from_disk(src)
    entries += _listed_entries(src, entries, lists)
    for add in adds:
        path, eq, file = add.partition("=")
        if not eq or not file:
            raise RomfsError("--add %s: PATH=FILE" % add)
        entries.append((path, _read_file(file)))
    data = pack(entries, opts["volume"], opts["version"], opts["align"], block, opts["program"])
    if opts["max"] is not None and len(data) > opts["max"]:
        raise RomfsError("%s: the image and its block are %d bytes, the partition %d: %s missing"
                         % (dest, len(data), opts["max"], _plural(len(data) - opts["max"])))
    _write_if_changed(dest, data)


def _load(path):
    try:
        with open(path, "rb") as f:
            return f.read()
    except OSError as e:
        raise RomfsError("%s: %s" % (path, e.strerror))


def _refuse_on_windows(paths):
    """for extract: the paths of a pack that would lead out of its directory on Windows, where a "\\" divides names as a
    "/" does, and a ":" ends the name of a drive"""
    for path in paths:
        if "\\" in path or ":" in path:
            raise RomfsError("%s is not extracted on Windows, where a name has no \\ and no :" % path)


def main(argv):
    args = argv[1:]
    try:
        if not args:
            raise _Usage()
        cmd, args = args[0], args[1:]
        if cmd == "pack":
            _pack_command(args)
        elif cmd == "list" and len(args) == 1:
            for path, kind, off, size in read(_load(args[0])).entries:
                print("%s/" % path if kind == DIR else "%d %d %s" % (off, size, path))
        elif cmd == "extract" and len(args) == 2:
            image = read(_load(args[0]))
            if os.name == "nt":
                _refuse_on_windows(image.dirs + list(image.files))
            for path in image.dirs:
                os.makedirs(os.path.join(args[1], path), exist_ok=True)
            os.makedirs(args[1], exist_ok=True)
            for path, (_, data) in image.files.items():
                _write_if_changed(os.path.join(args[1], path), data)
        elif cmd == "check" and len(args) == 1:
            read(_load(args[0]), strict=True)
        else:
            raise _Usage()
    except _Usage:
        sys.stderr.write("usage: dgx_romfs.py pack DIR|- IMAGE [--volume NAME] [--version V] [--program \"NAME NUMBER\"]"
                         " [--align N] [--max BYTES] [--add PATH=FILE]..."
                         " [--list KIND:PARTITION:LISTFILE]... [--no-block]\n"
                         "       dgx_romfs.py list IMAGE | extract IMAGE DIR | check IMAGE\n")
        return 2
    except RomfsError as e:
        sys.stderr.write("dgx_romfs: %s\n" % e)
        return 1
    except OSError as e:
        sys.stderr.write("dgx_romfs: %s\n" % e)
        return 1
    return 0


if __name__ == "__main__":
    sys.exit(main(sys.argv))
