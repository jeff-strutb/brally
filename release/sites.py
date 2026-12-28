#!/usr/bin/env python3
"""sites.py PACK OUT -- where the pointers of a converted cartridge are.

PACK is the tgrdata.bin (or tgrdata-jpn.bin) a computer's build of the game made
with --convert, whose two runs found each pointer (ports/tgrally/platform/os/pack.c).
OUT lists the place of each and nothing of the data, for the phones' apps, which
cannot start a second process and convert in one run with it (TGR_SITES)."""
import struct
import sys

HEAD = '<8sQIIIIQQQII'
b = open(sys.argv[1], 'rb').read()
magic, tables, version, ptr, nreg, nfile, data, arena, nreloc, nfn, _ = struct.unpack_from(HEAD, b)
if magic != b'TGRPACK\x01' or version != 1 or ptr != 8:
    sys.exit('sites.py: %s is not a pack' % sys.argv[1])
at = len(b) - 16 * nreloc
if struct.calcsize(HEAD) + 16 * nreg + 32 * nfile + ((data + 15) & ~15) + arena != at:
    sys.exit('sites.py: %s is damaged' % sys.argv[1])
sites = [struct.unpack_from('<Q', b, at + 16 * i)[0] for i in range(nreloc)]
with open(sys.argv[2], 'wb') as f:
    f.write(b'TGRSITES' + struct.pack('<QQ', tables, nreloc) + struct.pack('<%dQ' % nreloc, *sites))
print('%s: %d pointers' % (sys.argv[2], nreloc))
