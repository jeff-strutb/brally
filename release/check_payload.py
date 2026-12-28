#!/usr/bin/env python3
"""check_payload.py -- prove the programs a release ships carry none
of the original games' data.

A release payload is built with the data left out (ports/brally IMAGE=runtime,
ports/tgrally ROMDATA=file): the code is ours, the bytes come from the
player's dump at run time. This samples the original data -- the
initialised range of BRGlide.dll the port lifts (0x10077000..0x100BCE00) and
the cartridge from ROM 0x70AB0 on -- in 32-byte windows, keeps the windows
with enough distinct bytes to be meaningful, and fails if any binary window
appears in an executable. A window that is text (printable ASCII and NULs) is
reported but does not fail: the game's messages and file names are string
literals in the decompiled source, so the code carries them as the original
did. A phone's package (.apk, .ipa) is checked file by file, each as it unpacks.

    check_payload.py EXE...
"""
import os
import re
import struct
import sys
import zipfile

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
DLL = os.path.join(ROOT, 'reference/brally/orig/BRGlide.dll')
ROM = os.path.join(ROOT, 'reference/tgrally/Top Gear Rally (USA).z64')
WIN = 32


def dll_image():
    d = open(DLL, 'rb').read()
    e = struct.unpack_from('<I', d, 0x3C)[0]
    nsec, = struct.unpack_from('<H', d, e + 6)
    optsz, = struct.unpack_from('<H', d, e + 20)
    base, = struct.unpack_from('<I', d, e + 24 + 28)
    lo, hi = 0x10077000, 0x100BCE00
    out = bytearray(hi - lo)
    so = e + 24 + optsz
    for i in range(nsec):
        vsz, va, rsz, rp = struct.unpack_from('<IIII', d, so + 8 + 40 * i)
        a, b = max(lo, base + va), min(hi, base + va + max(vsz, rsz))
        n = max(0, min(b, base + va + rsz) - a)
        if a < b and n:
            out[a - lo:a - lo + n] = d[rp + (a - base - va):rp + (a - base - va) + n]
    return bytes(out)


def windows(blob, step):
    for o in range(0, len(blob) - WIN, step):
        w = blob[o:o + WIN]
        if len(set(w)) >= 12:
            yield o, w


def is_text(w):
    return all(32 <= b < 127 or b in (0, 9, 10, 13) for b in w)


def bodies(path):
    """(name, bytes) of an executable, or of each file in a phone's package"""
    name = os.path.basename(path)
    if not path.endswith(('.apk', '.ipa')):
        return [(name, open(path, 'rb').read())]
    with zipfile.ZipFile(path) as z:
        return [('%s: %s' % (name, i), z.read(i)) for i in z.namelist() if path.endswith('.ipa') or i.endswith(('.so', '.dex')) or 'assets/' in i]


# What a Windows program of a release may not have in it, in ASCII or UTF-16: a way to open a
# console or go through the shell, or a mention of one.  Virus scanners look for these, and players
# must never see such a window
SHELL = re.compile(rb'AllocConsole|AttachConsole|ShellExecute|WinExec|powershell|pwsh|cmd\.exe|command\.com|conhost|wscript|cscript'
                   rb'|mshta|rundll32|regsvr32|schtasks|\.bat\b|\.cmd\b|\.ps1\b|\.vbs\b', re.I)


def shell(path):
    """the shell's and console's names in a Windows program, and whether it is a console program"""
    b = open(path, 'rb').read()
    found = {m.group(0).decode() for t in (b, b[::2], b[1::2]) for m in SHELL.finditer(t)}   # (every other byte: UTF-16's)
    pe = int.from_bytes(b[0x3C:0x40], 'little')
    if int.from_bytes(b[pe + 0x5C:pe + 0x5E], 'little') != 2:
        found.add('a console program, not a windowed one')
    return sorted(found)


def main():
    exes = sys.argv[1:]
    if not exes:
        sys.exit(__doc__)
    sources = [('BRGlide.dll data', dll_image(), 64), ('Top Gear Rally ROM data', open(ROM, 'rb').read()[0x70AB0:], 512)]
    bad = 0
    for e in exes:
        if e.endswith('.exe') and shell(e):
            sys.exit('check_payload: %s has %s' % (e, ', '.join(shell(e))))
    for path, body in (b for e in exes for b in bodies(e)):
        for name, blob, step in sources:
            n = hits = text = 0
            for o, w in windows(blob, step):
                n += 1
                if w in body:
                    if is_text(w):
                        text += 1
                        continue
                    hits += 1
                    if hits <= 3:
                        print('%s: %s bytes at +0x%X found' % (path, name, o))
            print('%s: %d of %d windows of the %s found (and %d text windows: string literals of the source)'
                  % (path, hits, n, name, text))
            bad += hits
    if bad:
        sys.exit('check_payload: game data found in the payload')
    print('check_payload: clean')


if __name__ == '__main__':
    main()
