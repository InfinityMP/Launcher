"""Writes the archives tests/core/ArchiveTest.cpp reads (tests/fixtures/archives/), each a few hundred bytes.

ZIPs are written byte by byte here (stored entries), to hold what tools refuse to make: Unix modes, a link, a CP437
name, a backslash, "..", a password flag. RAR 5 comes from WinRAR's Rar.exe (7.x; it no longer writes RAR 4), 7z from
Windows' tar.exe (bsdtar, libarchive's 7z writer). The RAR 4 files are libarchive's own test files (BSD-2-Clause,
libarchive/test/test_read_format_rar*.rar.uu of libarchive 3.8.11), decoded: pass that folder as --libarchive-tests.

    py -I tools/fixtures/make_archives.py --libarchive-tests <libarchive-3.8.11>/libarchive/test
"""
import argparse
import binascii
import random
import shutil
import struct
import subprocess
import tempfile
import zlib
from pathlib import Path

OUT = Path(__file__).resolve().parents[2] / "tests" / "fixtures" / "archives"
RAR = r"C:\Program Files\WinRAR\Rar.exe"
TAR = r"C:\Windows\System32\tar.exe"

UNIX, FAT = 3, 0
UTF8_FLAG, LOCKED_FLAG = 0x0800, 0x0001


def zip_bytes(entries):
    """entries: (name bytes, data bytes, made-by system, Unix mode or 0, general flags)."""
    local, central = bytearray(), bytearray()
    for name, data, system, mode, flags in entries:
        crc = zlib.crc32(data)
        offset = len(local)
        local += struct.pack("<IHHHHHIIIHH", 0x04034B50, 20, flags, 0, 0, 0, crc, len(data), len(data), len(name), 0)
        local += name + data
        attr = (mode << 16) | (0x10 if name.endswith(b"/") else 0)
        central += struct.pack("<IHHHHHHIIIHHHHHII", 0x02014B50, (system << 8) | 30, 20, flags, 0, 0, 0, crc, len(data),
                               len(data), len(name), 0, 0, 0, 0, attr, offset)
        central += name
    end = struct.pack("<IHHHHIIH", 0x06054B50, 0, 0, len(entries), len(entries), len(central), len(local), 0)
    return bytes(local + central + end)


def write(name, data):
    (OUT / name).write_bytes(data)
    print(f"{name}: {len(data)} bytes")


def zips():
    write("unix.zip", zip_bytes([
        (b"Tool/", b"", UNIX, 0o040755, 0),
        (b"Tool/run.sh", b"#!/bin/sh\necho hi\n", UNIX, 0o100755, 0),
        (b"Tool/data.txt", b"data", UNIX, 0o100644, 0),
        (b"Tool/latest", b"run.sh", UNIX, 0o120777, 0),                       # a link inside
        (b"Tool/caf\x82.txt", b"cp437", FAT, 0, 0),                             # "cafe" with e acute, in CP437
        ("Tool/ñandú.txt".encode(), b"utf8", FAT, 0, UTF8_FLAG),
        (b"Tool\\Sub\\back.txt", b"back", FAT, 0, 0),                           # made on Windows, '\' as separator
    ]))
    write("link-out.zip", zip_bytes([
        (b"Mod/romfs/a.bin", b"a", UNIX, 0o100644, 0),
        (b"Mod/romfs/out", b"../../../outside", UNIX, 0o120777, 0),
    ]))
    write("traversal.zip", zip_bytes([(b"ok.txt", b"ok", FAT, 0, 0), (b"../evil.txt", b"evil", FAT, 0, 0)]))
    write("absolute.zip", zip_bytes([(b"/abs.txt", b"abs", UNIX, 0o100644, 0)]))
    write("drive.zip", zip_bytes([(b"C:\\drive.txt", b"drive", FAT, 0, 0)]))
    write("locked.zip", zip_bytes([(b"Mod/romfs/a.bin", bytes(range(12)) + b"secret", FAT, 0, LOCKED_FLAG)]))


def tree(root):
    mod = root / "Cool Mod"
    (mod / "Romfs").mkdir(parents=True)
    (mod / "Romfs" / "data.bin").write_bytes(b"romfs data " * 20)
    (mod / "readme.txt").write_bytes(b"hello")
    (mod / "Ünïcödé ñame.txt").write_bytes(b"unicode")
    return mod


def rars(work):
    tree(work)
    run = lambda *args: subprocess.run([RAR, *args], cwd=work, check=True, capture_output=True)
    run("a", "-ma5", "-s", "-m5", "-idq", "mod.rar", "Cool Mod")
    run("a", "-ma5", "-psecret", "-idq", "locked.rar", "Cool Mod")
    run("a", "-ma5", "-hpsecret", "-idq", "locked-headers.rar", "Cool Mod")
    random.seed(7)
    (work / "big.bin").write_bytes(bytes(random.getrandbits(8) for _ in range(6000)))
    run("a", "-ma5", "-m0", "-v3k", "-idq", "split.rar", "big.bin")
    for name in ("mod.rar", "locked.rar", "locked-headers.rar"):
        write(name, (work / name).read_bytes())
    write("split.part1.rar", (work / "split.part1.rar").read_bytes())


def sevens(work):
    tree(work)
    for name, method in (("mod.7z", "lzma2"), ("mod-ppmd.7z", "ppmd")):
        subprocess.run([TAR, "--format", "7zip", "--options", f"7zip:compression={method}", "-cf", name, "Cool Mod"],
                       cwd=work, check=True)
        write(name, (work / name).read_bytes())


def rar4(tests):
    for src, name in (("test_read_format_rar.rar.uu", "rar4.rar"),
                      ("test_read_format_rar_encryption_data.rar.uu", "rar4-locked.rar"),
                      ("test_read_format_rar_encryption_header.rar.uu", "rar4-locked-headers.rar")):
        data = bytearray()
        for line in (Path(tests) / src).read_text().splitlines():
            if line.startswith("begin") or line.strip() in ("", "end", "`"):
                continue
            data += binascii.a2b_uu(line)
        write(name, bytes(data))


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("--libarchive-tests", required=True)
    args = ap.parse_args()
    OUT.mkdir(parents=True, exist_ok=True)
    zips()
    for make in (rars, sevens):
        work = Path(tempfile.mkdtemp(prefix="infinity-fixtures-"))
        try:
            make(work)
        finally:
            shutil.rmtree(work, ignore_errors=True)
    rar4(args.libarchive_tests)


main()
