#!/usr/bin/env python3
"""globals.py -- one native definition per original data address, and the
table the platform lifts the original's initial values through.

The decomp's TUs only declare the game's data (`extern T D_80XXXXXX;`): in
the matching build the linker resolves every name to its ROM address.  The
native core needs a definition per address and the original's initial
values.  For every data symbol the TUs reference this picks one owning TU
(the one whose declaration has the most complete type), and writes

  build/tgrally/null-null/gen/own/<tu>.c   the TU itself (#include) followed by the
                                 definitions it owns and its rows of the
                                 symbol table: native address and size,
                                 original address and size, and the runs
                                 that lay the original's big-endian bytes
                                 into the native object
  build/tgrally/null-null/gen/tgr_syms.c   the objects' storage and the tables the platform
                                 lifts the cartridge's data through: each
                                 symbol's runs (its units, the native offset
                                 of each), the pointer tables, what every
                                 pointer points at (tgr_pts), the objects of
                                 the data the game has no name for (tgr_gaps:
                                 the cartridge's strings and tables between
                                 the symbols), and the function table
                                 (original address -> native function) for
                                 code pointers held in data.  Nothing here is
                                 derived from the cartridge: the values come
                                 from its data at start-up (platform/os/lift.c)
  build/tgrally/null-null/gen/objects.s    the names inside another object (its
                                 aliases)
  build/tgrally/null-null/globals.txt      what the source must resolve: an address
                                 declared at different sizes, an object
                                 that overlaps the next symbol

Layouts come from libclang (the `libclang` package in .venv), each TU read
twice: as IDO saw it (mips, ILP32 big-endian) and as the host compiles it.

Regions (original addresses; the USA cartridge's shown, a region's from
tools/tgrally/region.py):
  0x80000000..0x80200000, 0x80382BB0..0x80800000   fixed RAM: the areas the source
                                 names (FIXED below) are native objects, the rest the arena
  0x80200000..0x8026FAB0   code (data names here are reported)
  0x8026FAB0..0x802AC400   .data/.rodata: defined, values lifted from the ROM
  0x802AC400..0x80382BB0   .bss: defined, zero

Europe and Japan (TGR_REGION=eur|jpn): the source names USA addresses, as
the decomp does; each is placed at its home in the region's cartridge
through config/tgrally/<region>/addrmap.csv.  A name only that region has
(eur_D_80XXXXXX, or a name in config/tgrally/<region>/symbols_tgr.csv) is at
its own address.  gen/tgr_region.h gives the core and the platform the
region's image bounds and TGR_AT(80XXXXXX): a USA address written in the
port's code, at its home in the region.
"""
import bisect
import csv
import os
import re
import subprocess
from concurrent.futures import ProcessPoolExecutor

import clang.cindex as ci

ROOT = os.path.dirname(os.path.dirname(os.path.dirname(os.path.dirname(os.path.abspath(__file__)))))
import sys
sys.path.insert(0, os.path.join(ROOT, 'tools/tgrally'))
import region as R  # noqa: E402  (TGR_REGION: the cartridge the build is made from)
OUT = os.path.join(ROOT, os.environ.get('OUT', 'build/tgrally/null-null'))
GEN = os.path.join(OUT, 'gen')
NATIVE = os.environ.get('TGR_TARGET') or subprocess.run(['clang', '-dumpmachine'], capture_output=True,
                                                         text=True).stdout.strip()
N64 = 'mips-linux-gnu'
# libclang carries no system headers: on macOS the native read needs the SDK
# (without it stdint.h is missing and every native layout comes out empty)
SYSROOT = []
if 'apple' in NATIVE:
    SYSROOT = ['-isysroot', os.environ.get('SDKROOT') or subprocess.run(
        ['xcrun', '--show-sdk-path'], capture_output=True, text=True).stdout.strip()]
elif 'linux' in NATIVE:      # (ports/brally/tools/linuxcc.sh's sysroot)
    SYSROOT = ['--sysroot', os.environ.get('LINUX_SYSROOT') or os.path.join(ROOT, 'tools/toolchains/linux/sysroot')]
elif 'w64' in NATIVE or 'mingw' in NATIVE:      # (ports/brally/tools/wincc.sh's: mingw-w64's headers)
    _mg = subprocess.run(['x86_64-w64-mingw32-gcc', '-print-sysroot'], capture_output=True,
                         text=True).stdout.strip() + '/x86_64-w64-mingw32'
    SYSROOT = ['--sysroot', _mg, '-isystem', _mg + '/include']

# the region's image: .text, .data/.rodata, .bss (tools/tgrally/region.py)
TEXT_LO, DATA_LO, BSS_LO, BSS_HI = R.BASE, R.DATA_VA, R.BSS_S, R.BSS_E
ARENA_LO, ARENA_HI = 0x80000000, 0x80800000

# names the platform defines (libultra's own data)
PLATFORM = {'osTvType', 'osClockRate', 'osRomBase', 'osResetType', 'osMemSize', 'osAppNMIBuffer',
            'inflate_mask'}
# The fixed RAM areas the source names (outside the program image, where the
# declarations are unsized): each a native object of its own.  A name maps to
# its span (the original addresses it covers) and its native size; the
# microcode's addresses (rspbootTextStart ...) the game never took are gone.
#   D_80000400  the Z buffer: low resolution's span, high resolution's storage
#   D_80025C00  the track's area, up to the ghost's buffer (TGR_AT(80197000))
#   D_801B5000  the two low-resolution frame buffers D_801B5000 and D_801DA800,
#               with the 6 buffers' room the high-resolution layout takes before them
#   D_803C8000  the four cars' model buffers, D_803D5F88 the second's
#   jpn_D_803837A0  (Japan) the free memory after .bss, to 0x803B1000: the glyph cache
FIXED_NAMES = ('D_80000400', 'D_80025C00', 'D_801B5000', 'D_801DA800', 'D_803C8000', 'D_803D5F88',
               'jpn_D_803837A0')

K = ci.TypeKind


def region(a):
    if a < TEXT_LO or a >= BSS_HI:
        return 'arena'
    if a < DATA_LO:
        return 'code'
    if a < BSS_LO:
        return 'data'
    return 'bss'


def symbol_addresses():
    syms = {}
    for r in csv.DictReader(open(os.path.join(ROOT, 'config/tgrally/symbols_tgr.csv'))):
        try:
            v = R.to_region(int(r['va'], 16))
        except (KeyError, ValueError):
            continue
        if v is not None:
            syms[r['name']] = v
    if R.REGION != 'usa':
        p = os.path.join(R.config_dir(), 'symbols_tgr.csv')
        if os.path.exists(p):
            for r in csv.DictReader(open(p)):
                syms[r['name']] = int(r['va'], 16)
    return syms


_USA_MAPPED = None
INSIDE = {}                     # name -> (USA container, offset): placed inside a mapped object


def to_region_inside(v):
    """A USA address the region's map does not pair, placed inside the
    nearest mapped object below it (within 0x200 bytes) at the same offset:
    an element or field of an object the map does pair (the rule
    tools/tgrally/n64build.py's place() follows for an addend)."""
    global _USA_MAPPED
    if _USA_MAPPED is None:
        _USA_MAPPED = sorted(R.addrmap())
    i = bisect.bisect_right(_USA_MAPPED, v) - 1
    if i < 0 or v - _USA_MAPPED[i] > 0x200:
        return None, None
    u = _USA_MAPPED[i]
    return R.addrmap()[u] + (v - u), u


def addr_of(name, syms):
    m = re.match(r'^(?:(usa|eur|jpn)_)?D_([0-9A-Fa-f]{8})$', name)
    if m:
        if m.group(1) is None:
            v = int(m.group(2), 16)
            h = R.to_region(v)
            if h is None and R.REGION != 'usa':
                h, u = to_region_inside(v)
                if h is not None:
                    INSIDE[name] = (u, v - u)
            return h
        return int(m.group(2), 16) if m.group(1) == R.REGION else None
    return syms.get(name)


# ------------------------------------------------------------ the type walk
class Unlayable(Exception):
    pass


def leaves(t, off=0):
    """[(off, kind, size, pointee)] of a type: kind 'b' a unit of `size`
    bytes to swap, 'p' a pointer (its pointee type)."""
    t = t.get_canonical()
    k = t.kind
    if k in (K.POINTER, K.BLOCKPOINTER):
        return [(off, 'p', t.get_size(), t.get_pointee() if k == K.POINTER else None)]
    if k == K.CONSTANTARRAY:
        es = t.element_type.get_canonical().get_size()
        el = leaves(t.element_type)
        return [(off + i * es + o, kd, s, pt) for i in range(t.element_count) for o, kd, s, pt in el]
    if k == K.RECORD:
        decl = t.get_declaration()
        fields = list(t.get_fields())
        if decl.kind == ci.CursorKind.UNION_DECL:
            fields = fields[:1]
        out = []
        for f in fields:
            if f.is_bitfield():
                raise Unlayable('bitfield %s' % f.spelling)
            out += leaves(f.type, off + f.get_field_offsetof() // 8)
        return out
    if k in (K.INCOMPLETEARRAY, K.FUNCTIONPROTO, K.FUNCTIONNOPROTO, K.VOID):
        raise Unlayable('type %s has no layout' % t.spelling)
    s = t.get_size()
    if s <= 0:
        raise Unlayable('type %s has no size' % t.spelling)
    return [(off, 'b', s, None)]


MAXLEAVES = 4096        # a pointee with more leaves is not typed (the pointer keeps its target raw)


def pointee_key(p0, p1, reg):
    """What a pointer points at, as the cartridge's data is laid out in it
    and as the host lays it out: registered in reg under a key, or None when
    it is raw bytes (a string, a byte table) or has no layout.  The data an
    object lies in without a symbol is lifted with this layout."""
    if p0 is None or p1 is None:
        return None
    p0, p1 = p0.get_canonical(), p1.get_canonical()
    bad = (K.VOID, K.FUNCTIONPROTO, K.FUNCTIONNOPROTO, K.INCOMPLETEARRAY)
    if p0.kind in bad or p1.kind in bad or p0.kind != p1.kind:
        return None
    s0, s1 = p0.get_size(), p1.get_size()
    if s0 <= 1 or s1 <= 0:
        return None
    key = '%s|%d|%d' % (p0.spelling, s0, s1)
    if key in reg:
        return key
    reg[key] = None                     # (a type that points at itself)
    try:
        a, b = leaves(p0), leaves(p1)
    except Unlayable:
        del reg[key]
        return None
    if len(a) != len(b) or len(a) > MAXLEAVES or not any(x[1] == 'p' or x[2] > 1 for x in a):
        del reg[key]
        return None
    a3, b3, keys = split_leaves(a, b, reg)
    try:
        pair_runs(a3, b3, keys, True)
    except Unlayable:
        del reg[key]
        return None
    reg[key] = dict(n64=s0, nat=s1, l0=a3, l1=b3, keys=keys)
    return key


def split_leaves(a, b, reg):
    """the two ABIs' leaf lists as triples, and the key of what each
    pointer leaf points at"""
    keys = [pointee_key(x[3], y[3], reg) if x[1] == 'p' else None for x, y in zip(a, b)]
    return [x[:3] for x in a], [y[:3] for y in b], keys


def paths(t, path='', off=0):
    """[(off, size, path)] of a type's scalar and pointer members, the path
    as C spells it after the object's name (".w", "[3].x")."""
    t = t.get_canonical()
    k = t.kind
    if k == K.CONSTANTARRAY:
        es = t.element_type.get_canonical().get_size()
        el = paths(t.element_type)
        out = [(off + i * es + o, z, '%s[%d]%s' % (path, i, p)) for i in range(t.element_count)
               for o, z, p in el]
        return out
    if k == K.RECORD:
        out = []
        for f in t.get_fields():
            if f.is_bitfield():
                continue
            out += paths(f.type, path + '.' + f.spelling, off + f.get_field_offsetof() // 8)
        return out
    return [(off, max(1, t.get_size()), path)]


def pair_runs(n64, nat, keys, full):
    """Pair the two leaf lists into strided runs:
    [(n64off, natoff, size (0 = pointer), count, n64stride, natstride, pointee)].
    full: every unit, bytes included (an object whose native layout differs
    from the cartridge's is built unit by unit); else the units of more than
    a byte (the layouts agree: the bytes are copied, these turned native)."""
    if len(n64) != len(nat):
        raise Unlayable('leaf count differs (%d/%d)' % (len(n64), len(nat)))
    out = []
    for (o0, k0, s0), (o1, k1, s1), pk in zip(n64, nat, keys):
        if k0 != k1 or (k0 == 'b' and s0 != s1):
            raise Unlayable('leaf kinds differ at %d' % o0)
        s = s0 if k0 == 'b' else 0
        if s == 1 and not full:
            continue
        if out:
            a0, a1, asz, n, st0, st1, ak = out[-1]
            if asz == s and ak == pk:
                if n == 1 and o0 > a0 and o1 > a1:
                    out[-1] = (a0, a1, asz, 2, o0 - a0, o1 - a1, ak)
                    continue
                if n > 1 and o0 == a0 + n * st0 and o1 == a1 + n * st1:
                    out[-1] = (a0, a1, asz, n + 1, st0, st1, ak)
                    continue
        out.append((o0, o1, s, 1, 0, 0, pk))
    return out


def tus():
    out = []
    for dp, dn, fn in os.walk(os.path.join(ROOT, 'ports/tgrally/src')):
        out += [os.path.relpath(os.path.join(dp, f), ROOT) for f in fn if f.endswith('.c')]
    return sorted(out)


def parse(tu, target):
    idx = ci.Index.create()
    inc = os.path.join(ROOT, 'ports/tgrally/platform/include')
    extra = ['-nostdinc', '-I' + os.path.join(ROOT, 'ports/tgrally/tools/include')] if target == N64 else SYSROOT
    return idx.parse(os.path.join(ROOT, tu), args=['-target', target, '-std=gnu89', '-w', '-DTGR_NO_LIBC',
                                                    '-DTGR_REGION_%s=1' % R.REGION.upper()] + extra + [
                                                    '-I' + os.path.join(ROOT, 'ports/tgrally/include'),
                                                    '-I' + inc, '-include', os.path.join(inc, 'tgr_os.h'),
                                                    '-include', os.path.join(inc, 'tgr_core.h'),
                                                    '-include', os.path.join(GEN, 'tgr_region.h')])


def scan(tu):
    """Every top-level data variable a TU declares, read at both ABIs."""
    syms = symbol_addresses()
    out = {}
    reg = {}                    # what pointers here point at (pointee_key)
    seen = [{}, {}]
    used = set()
    for abi, target in enumerate((N64, NATIVE)):
        tree = parse(tu, target)
        if abi == 0:
            used = {c.spelling for c in tree.cursor.walk_preorder()
                    if c.kind == ci.CursorKind.DECL_REF_EXPR}
        top = list(tree.cursor.get_children())
        local = [c for c in tree.cursor.walk_preorder()
                 if c.kind == ci.CursorKind.VAR_DECL and c.storage_class == ci.StorageClass.EXTERN
                 and c.lexical_parent and c.lexical_parent.kind != ci.CursorKind.TRANSLATION_UNIT]
        for c in top + local:
            if c.kind != ci.CursorKind.VAR_DECL:
                continue
            if addr_of(c.spelling, syms) is None or c.spelling in PLATFORM:
                continue
            if c.storage_class == ci.StorageClass.EXTERN and c.spelling not in used:
                continue
            seen[abi].setdefault(c.spelling, []).append(c)
    recs = {}
    for abi, target in enumerate((N64, NATIVE)):
        for c in parse(tu, target).cursor.walk_preorder():
            if c.kind in (ci.CursorKind.STRUCT_DECL, ci.CursorKind.UNION_DECL) and c.is_definition():
                f = c.location.file.name if c.location.file else ''
                if '/ports/tgrally/' not in f:
                    continue
                key = (os.path.relpath(f, ROOT), c.location.line, c.spelling or c.type.spelling)
                recs.setdefault(key, [None, None])[abi] = c.type.get_size()
    out['__records__'] = recs
    for name, cs0 in seen[0].items():
        cs1 = seen[1].get(name, cs0)

        def pick(cs):
            done = [c for c in cs if c.type.get_canonical().kind != K.INCOMPLETEARRAY]
            return (done or cs)[-1]
        c0, c1 = pick(cs0), pick(cs1)
        t0, t1 = c0.type.get_canonical(), c1.type.get_canonical()
        if any(c.storage_class == ci.StorageClass.STATIC for c in cs0):
            st = 'static'
        elif all(c.storage_class == ci.StorageClass.EXTERN for c in cs0):
            st = 'extern'
        else:
            st = ''
        complete = t0.kind != K.INCOMPLETEARRAY
        err = l0 = l1 = el = els = pk = None
        if complete:
            try:
                l0, l1, pk = split_leaves(leaves(t0), leaves(t1), reg)
            except Unlayable as e:
                err = str(e)
        else:
            el = c0.type.element_type.spelling
            els = t0.element_type.get_canonical().get_size()
            nels = t1.element_type.get_canonical().get_size()
            try:
                l0, l1, pk = split_leaves(leaves(t0.element_type), leaves(t1.element_type), reg)
            except Unlayable as e:
                err = str(e)
        try:
            pth = paths(t0) if complete and t0.get_size() <= 0x10000 else None
        except Exception:
            pth = None
        tt = t0
        while tt.kind in (K.CONSTANTARRAY, K.INCOMPLETEARRAY):
            tt = tt.element_type.get_canonical()
        ptr = tt.kind in (K.POINTER, K.BLOCKPOINTER)
        out[name] = dict(ptr=ptr, paths=pth, spelling=c0.type.spelling, st=st, complete=complete,
                         n64=t0.get_size() if complete else None, nat=t1.get_size() if complete else None,
                         nat_el=None if complete else t1.element_type.get_canonical().get_size(),
                         l0=l0, l1=l1, elem=el, elsize=els, natelsize=None if complete else nels, err=err,
                         pk=pk)
    out['__pts__'] = reg
    return tu, out


def implemented():
    """{original address: function name} from the core's @implements tags
    (each at its home in the region's cartridge)."""
    out = {}
    for tu in tus():
        for usa, va, name, line in R.tags(open(os.path.join(ROOT, tu)).read()):
            if va is not None:
                out[va] = name
    return out


VA_USE = re.compile(r'\bTGR_AT\(([0-9A-Fa-f]{8})\)')


def region_header():
    """gen/tgr_region.h: the image bounds and every TGR_AT(80XXXXXX) the
    port's code writes, at its home in the region's cartridge."""
    used = set()
    for top in ('ports/tgrally/src', 'ports/tgrally/include', 'ports/tgrally/platform'):
        for dp, dn, fn in os.walk(os.path.join(ROOT, top)):
            for f in fn:
                if f.endswith(('.c', '.h', '.m')):
                    used |= {int(x, 16) for x in VA_USE.findall(open(os.path.join(dp, f), errors='replace').read())}
    lines = ['/* generated by ports/tgrally/tools/globals.py: the cartridge the build is made from */',
             '#ifndef TGR_REGION_H', '#define TGR_REGION_H',
             '#define TGR_REGION_NAME "%s"' % R.REGION,
             '#define TGR_TEXT_LO   0x%08Xu' % R.BASE,
             '#define TGR_DATA_VA   0x%08Xu   /* .data/.rodata */' % R.DATA_VA,
             '#define TGR_DATA_ROM  0x%Xu' % R.TEXT_E,
             '#define TGR_DATA_END  0x%Xu' % R.DATA_E,
             '#define TGR_BSS_LO    0x%08Xu' % R.BSS_S,
             '#define TGR_BSS_HI    0x%08Xu' % R.BSS_E,
             '#define TGR_AT(usa) TGR_AT_##usa     /* a place in the USA cartridge (a ROM offset or data address), at its home in this one */']
    missing = []
    for v in sorted(used):
        h = R.to_region(v)
        if h is None:
            missing.append(v)
            continue
        lines.append('#define TGR_AT_%08X 0x%08Xu' % (v, h))
    lines += ['#endif', '']
    os.makedirs(GEN, exist_ok=True)
    p = os.path.join(GEN, 'tgr_region.h')
    txt = '\n'.join(lines)
    if not os.path.exists(p) or open(p).read() != txt:
        open(p, 'w').write(txt)
    return ['TGR_AT(%08X): no home in %s' % (v, R.REGION) for v in missing]


def declare(spelling, name, count=None):
    """A definition of name, the type spelled as clang spells it."""
    t = spelling
    if count is not None:
        t = t.replace('[]', '[%d]' % count, 1)
    if '(*' in t:
        return t.replace('(*', '(*' + name, 1) + ';'
    m = re.match(r'^(.*?)\s*((?:\[\d*\])+)$', t)
    if m:
        return '%s %s%s;' % (m.group(1), name, m.group(2))
    return '%s %s;' % (t, name)


def tag_of(tu):
    return re.sub(r'\W', '_', os.path.relpath(tu, 'ports/tgrally/src')[:-2])


def rel(path, frm):
    return os.path.relpath(os.path.join(ROOT, path), frm)


def nat_off(runs, d):
    """The native offset of byte d of an object laid out unit by unit (its runs)."""
    for o0, o1, z, n, s0, s1, pk in runs:
        z0 = z or 4
        if n == 1 or s0 == 0:
            if o0 <= d < o0 + z0:
                return o1 + d - o0
        elif d >= o0 and (d - o0) // s0 < n and (d - o0) % s0 < z0:
            return o1 + (d - o0) // s0 * s1 + (d - o0) % s0
    return None


def fill_runs(l0, l1, n0, nn):
    """Byte runs for what the leaves of an object whose layouts differ leave
    out (padding, the other members of a union): each at the distance past
    the leaf before it that it has on the cartridge."""
    out = []
    e0 = e1 = 0

    def gap(g0, g1, h0, h1):
        n = min(g1 - g0, h1 - h0)
        if n > 0:
            out.append((g0, h0, 1, n, 1 if n > 1 else 0, 1 if n > 1 else 0, None))
    for (o0, k0, z0), (o1, k1, z1) in sorted(zip(l0, l1)):
        if o0 > e0:
            gap(e0, o0, e1, o1)
        e0, e1 = max(e0, o0 + z0), max(e1, o1 + z1)
    gap(e0, n0, e1, nn)
    return out


def layout_runs(l0, l1, keys, n0, nn):
    """(shifted, runs) of a type's layout: shifted when the host lays it out
    differently from the cartridge (a pointer is 8 bytes, a record grows),
    its runs then covering every byte; else the multi-byte units only."""
    shifted = nn != n0 or any(k == 'p' for _, k, _ in l0) or any(x[0] != y[0] for x, y in zip(l0, l1))
    if not shifted:
        return False, pair_runs(l0, l1, keys, False)
    return True, sorted(pair_runs(l0, l1, keys, True) + fill_runs(l0, l1, n0, nn), key=lambda r: r[0])


def main():
    va_report = region_header()
    syms = symbol_addresses()
    with ProcessPoolExecutor(14) as ex:
        per_tu = dict(ex.map(scan, tus()))

    report, layout = list(va_report), {}
    decl, pts = {}, {}
    for tu, rows in per_tu.items():
        for key, v in rows.pop('__pts__').items():
            if v is not None:
                pts.setdefault(key, v)
        for key, (n0, n1) in rows.pop('__records__').items():
            if n0 != n1:
                layout[key] = (n0, n1)
        for name, row in rows.items():
            row['tu'] = tu
            decl.setdefault(name, []).append(row)
    for (f, line, name), (n0, n1) in sorted(layout.items()):
        if 'zlib' in f or 'zinfl' in f:
            continue                    # zlib's own state: native, never in game memory
        report.append('%s:%d: %s is %s bytes natively, %s on the N64 (a native pointer in game memory)'
                      % (f, line, name, n1, n0))
    allv = sorted({addr_of(n, syms) for n in decl})

    def extent(a):
        i = bisect.bisect_right(allv, a)
        lim = TEXT_LO if a < TEXT_LO else BSS_LO if DATA_LO <= a < BSS_LO else \
            BSS_HI if a < BSS_HI else ARENA_HI
        nxt = allv[i] if i < len(allv) else lim
        return min(nxt, lim) - a

    # the fixed RAM areas the source names: one native object each (FIXED_NAMES)
    def at(n):
        return addr_of(n, syms) if n in decl else None
    fixed = {}                          # name -> (span, native size)
    z, t, c, c1 = at('D_80000400'), at('D_80025C00'), at('D_803C8000'), at('D_803D5F88')
    if z is not None:                   # the low-resolution Z buffer; the high-resolution one's room natively
        span = t - z if t and t > z else 0x25800
        fixed['D_80000400'] = (span, 4 * span)
    if t is not None:                   # the track's area, to the ghost's buffer
        ghost = R.to_region(0x80197000)
        span = ghost - t if ghost and ghost > t else 0x171400
        fixed['D_80025C00'] = (span, span)
    if c is not None:                   # the four cars' model buffers
        stride = c1 - c if c1 and c1 > c else 0xDF88
        fixed['D_803C8000'] = (4 * stride, 4 * stride)
    j = at('jpn_D_803837A0')
    if j is not None:                   # Japan's glyph cache: the free memory after .bss
        fixed['jpn_D_803837A0'] = (0x803B1000 - j, 0x803B1000 - j)
    fb = None                           # (address of the area, one buffer's size)
    f0, f1 = at('D_801B5000'), at('D_801DA800')
    if f0 is not None:
        sz = f1 - f0 if f1 and f1 > f0 else 0x25800
        fb = (f0 - 6 * sz, sz)
    fbnames = ('D_801B5000', 'D_801DA800')

    arena, lift, native, allunits = [], [], [], []
    for name in sorted(decl, key=lambda n: addr_of(n, syms)):
        a = addr_of(name, syms)
        rows = decl[name]
        reg = region(a)
        if name in fixed:
            allunits.append((name, a, 0, [], fixed[name][0], fixed[name][1], False, []))
            continue
        if name in fbnames or name == 'D_803D5F88':
            allunits.append((name, a, 0, [], 0, 0, False, []))     # (a name inside a fixed area's object)
            continue
        if reg == 'code':
            report.append('%s: a data name inside .text (%s)' % (
                name, ', '.join(sorted({os.path.basename(r['tu']) for r in rows}))))
            continue
        is_native = any(r['ptr'] for r in rows) and reg != 'arena'
        for r in rows:
            if r['st'] != 'extern':
                report.append('%s: defined in %s (game data lives in the arena: declare it extern)' % (
                    name, r['tu']))
            if r['nat'] is not None and r['nat'] != r['n64'] and not is_native:
                report.append('%s: %s is %s bytes natively, %s on the N64 (%s)' % (
                    name, r['spelling'], r['nat'], r['n64'], os.path.basename(r['tu'])))
        n64s = sorted({r['n64'] for r in rows if r['n64'] is not None})
        if any(r['ptr'] for r in rows) and reg != 'arena':
            # a pointer variable or a table of pointers: a native object (its
            # values native pointers), outside the arena
            if not all(r['ptr'] for r in rows):
                report.append('%s: a pointer in some files, not in others: %s' % (name, '; '.join(
                    '%s %s' % (os.path.basename(r['tu']), r['spelling']) for r in rows)))
            n0 = max(n64s) if n64s else 0
            if not any(r['complete'] for r in rows):
                n0 = extent(a)
            pkey = None                 # what each pointer in it points at
            for r in rows:
                if r['pk'] and r['pk'][0]:
                    pkey = r['pk'][0]
            native.append((name, a, max(1, n0 // 4), reg == 'data', pkey))
            continue
        units = {}
        for r in rows:
            if r['l0'] and not re.search(r'char \[|char\[|be(16|32)_t|^char$', r['spelling']):
                for o, k, z in r['l0']:
                    units.setdefault(o, set()).add(4 if k == 'p' else z)
        clash = sorted(o for o, zs in units.items() if len(zs) > 1)
        if clash:
            report.append('%s: +0x%X read at different widths: %s' % (name, clash[0], '; '.join(
                '%s %s' % (os.path.basename(r['tu']), r['spelling']) for r in rows)))
        if reg == 'arena':
            arena.append((name, a))
            continue
        owner = max(rows, key=lambda r: (r['complete'], r['n64'] or 0, '*' in r['spelling'], -len(r['tu'])))
        ext = extent(a)
        if owner['err']:                # no layout (a bitfield): its bytes, as the cartridge has them
            report.append('%s: cannot lay out %s: %s (kept as bytes)' % (name, owner['spelling'], owner['err']))
            n0 = owner['n64'] if owner['complete'] and owner['n64'] and owner['n64'] > 0 else ext
            span = max([r['n64'] or 0 for r in rows] + [n0])
            allunits.append((name, a, n0, [], span, max([span] + [r['nat'] or 0 for r in rows if r['complete']]),
                             False, []))
            continue
        lv = owner['l0'] or []
        lv1 = owner['l1'] or []
        pk = owner['pk'] or []
        n0 = owner['n64']
        nn = owner['nat']
        if not owner['complete']:
            es = owner['elsize'] or 1
            nes = owner['natelsize'] or es
            if ext < 2 * es:
                report.append('%s: %s[] runs to the next name, %d bytes on: give it its size (%s)' % (
                    name, owner['elem'], ext, os.path.basename(owner['tu'])))
            cnt = max(1, ext // es)
            lv = [(i * es + o, k, z) for i in range(cnt) for o, k, z in lv]
            lv1 = [(i * nes + o, k, z) for i in range(cnt) for o, k, z in lv1]
            pk = pk * cnt
            n0 = cnt * es
            nn = cnt * nes
        elif n0 > ext:
            report.append('%s: %s is %d bytes, the next symbol %d bytes on (%s)' % (
                name, owner['spelling'], n0, ext, os.path.basename(owner['tu'])))
        if n0 is not None and n0 < 0:
            report.append('%s: %s has no size in %s (a type the TU does not define)' % (
                name, owner['spelling'], os.path.basename(owner['tu'])))
            arena.append((name, a))
            continue
        shifted, full = layout_runs(lv, lv1, pk, n0, nn)
        units = [(o, z) for o, k, z in lv if z > 1 and k == 'b']
        # what other declarations know of bytes the owner leaves as padding
        # (one TU's view of a record often names fields another pads over)
        if owner['complete'] and not shifted:
            taken = bytearray(n0 or 0)
            for o, z in units:
                taken[o:o + z] = b'\x01' * z
            more = {}
            for r in rows:
                if r is owner or not r['complete'] or not r['l0'] or \
                        re.search(r'char \[|char\[|be(16|32)_t|^char$', r['spelling']):
                    continue
                for o, k, z in r['l0']:
                    z = 4 if k == 'p' else z
                    if z > 1 and o + z <= len(taken) and not any(taken[o:o + z]):
                        more.setdefault(o, set()).add(z)
            for o, zs in sorted(more.items()):
                z = zs.pop()
                if zs or any(taken[o:o + z]):
                    continue            # declarations disagree here: left to the report
                taken[o:o + z] = b'\x01' * z
                units.append((o, z))
            units.sort()
        # the object's storage: what its types span there, and natively
        span = max([r['n64'] or 0 for r in rows] + [n0 or 0])
        if not owner['complete']:
            span = max(span, ext)       # an array of unknown length: every byte to the next name
        nsz = max([span] + [r['nat'] or 0 for r in rows if r['complete']])
        if shifted:
            nsz = max(nsz, nn or 0)
        allunits.append((name, a, n0, [] if shifted else units, span, nsz, shifted, full if shifted else []))

    # a name inside another object (D_802723D4 in D_802723D0[3]) names
    # units its container already swaps: each byte is swapped once, by the
    # first (containing) symbol; a unit laid out differently is reported
    claimed = {}
    for i, (name, a, n0, units, span, nsz, shifted, full) in enumerate(allunits):
        keep = []
        for o, z in units:
            u = a + o
            have = [claimed.get(u + k) for k in range(z)]
            if not any(have):
                keep.append((o, z))
                for k in range(z):
                    claimed[u + k] = (u, z, name)
            elif have[0] is None or have[0][:2] != (u, z) or any(h != have[0] for h in have):
                report.append('%s: +0x%X (%d bytes) overlaps %s laid out differently' % (
                    name, o, z, next(h for h in have if h)[2]))
        allunits[i] = (name, a, n0, keep, span, nsz, shifted, full)

    # names inside another object: what the source must spell as a member
    def span_of(nm):
        if nm in fixed:
            return fixed[nm][0]
        return max([r['n64'] or 0 for r in decl[nm]] or [0])
    spans = sorted((a, n, nm) for nm in decl for (a, n) in [(addr_of(nm, syms), span_of(nm))]
                   if nm not in fbnames)
    starts = [x[0] for x in spans]
    aliases, alias_list = [], []
    for name in decl:
        if name in fbnames:
            continue
        a = addr_of(name, syms)
        i = bisect.bisect_right(starts, a) - 1
        while i >= 0:
            sa, sz, sn = spans[i]
            if sn != name and sa < a < sa + sz:
                own = max(decl[sn], key=lambda r: r['n64'] or 0)
                d = a - sa
                pth = [p for o, z, p in (own['paths'] or []) if o <= d < o + z]
                aliases.append('%s %s %s +0x%X' % (name, sn, pth[0] if pth else '?', d))
                alias_list.append((name, sn, d))
                break
            if sa + 0x10000 < a:
                break
            i -= 1
    if fb:                              # the buffers' names, inside the area they share with the high-resolution layout
        for nm in fbnames:
            if nm in decl:
                d = addr_of(nm, syms) - fb[0]
                aliases.append('%s tgr_fbarea [%d] +0x%X' % (nm, d // fb[1], d))
                alias_list.append((nm, 'tgr_fbarea', d))
        allunits.append(('tgr_fbarea', fb[0], 0, [], 8 * fb[1], 8 * fb[1], False, []))
    open(os.path.join(OUT, 'aliases.txt'), 'w').write('\n'.join(sorted(aliases)) + '\n')

    # a pointer variable must be its own object: one inside another object
    # is a member of it, in game memory, and holds an original address
    natset = {x[0] for x in native}
    for line in aliases:
        nm, owner = line.split()[:2]
        if nm in natset:
            report.append('%s: a pointer-typed member of %s (%s): declare it TgrAddr' % (nm, owner, line))

    # every movable .data/.bss symbol is an ordinary native object (storage
    # in gen/tgr_syms.c); a name inside another object is an alias of it
    # (gen/objects.s, which defines such a container itself so the assembler
    # can place the alias).  An address the game keeps of one (tgr_addr.h)
    # is found through tgr_objs.
    alias_of = {}
    for nm, own, d in alias_list:
        alias_of[nm] = (own, d)
    info = {n: (a, n0, units, span, nsz, sh, full) for n, a, n0, units, span, nsz, sh, full in allunits}

    def root(nm):
        off = 0
        while nm in alias_of:
            nm, d = alias_of[nm]
            off += d
        return nm, off
    objs = {}       # root -> [address, span, native size, units, aliases (native offsets), shifted, runs]
    for name, a, n0, units, span, nsz, sh, full in allunits:
        r, off = root(name)
        if r not in info:
            raise SystemExit('globals: %s is inside %s, which is not a movable object' % (name, r))
        o = objs.setdefault(r, [info[r][0], info[r][3], info[r][4], [], [], info[r][5], info[r][6]])
        if r != name:
            noff = off
            if o[5]:                    # a container laid out unit by unit: the name's own offset there
                noff = nat_off(o[6], off)
                if noff is None:
                    report.append('%s: +0x%X of %s is no unit of it natively' % (name, off, r))
                    noff = off
            o[1] = max(o[1], off + span)
            o[2] = max(o[2], noff + nsz)
            o[4].append((name, noff))
        if not o[5]:
            o[3] += [(off + uo, z) for uo, z in units]
    os.makedirs(GEN, exist_ok=True)

    # the runs: each unit of an object, where the cartridge has it and where
    # the host does (off, aoff, size, count, stride, astride, pointee)
    runlist = []
    ptidx, pt_rows = {}, []

    def ptref(key):
        """index (1 on) of a pointee's layout in tgr_pts; 0 for raw bytes"""
        if not key or key not in pts:
            return 0
        if key in ptidx:
            return ptidx[key]
        v = pts[key]
        ptidx[key] = i = len(pt_rows) + 1
        pt_rows.append(None)
        shifted, rs = layout_runs(v['l0'], v['l1'], v['keys'], v['n64'], v['nat'])
        rs = [r[:6] + (ptref(r[6]),) for r in rs]
        pt_rows[i - 1] = (v['n64'], v['nat'], len(runlist), len(rs), 1 if shifted else 0)
        runlist.extend(rs)
        return i

    def strided(units):
        r0 = len(runlist)
        rs = []
        for o, z in sorted(units):
            if rs:
                ro, ra, rz, rc, rst, rat, rp = rs[-1]
                if rz == z and (rc == 1 and o > ro or rc > 1 and o == ro + rc * rst):
                    rs[-1] = (ro, ra, rz, rc + 1, rst if rc > 1 else o - ro, rat if rc > 1 else o - ro, 0)
                    continue
            rs.append((o, o, z, 1, 0, 0, 0))
        runlist.extend(rs)
        return r0, len(rs)
    obj_rows, reg_as = [], {}
    if fb:                              # the frame buffers' area is found by its upper two buffers
        reg_as['tgr_fbarea'] = (f0, 2 * fb[1], 'D_801B5000', 2 * fb[1])
    for name in objs:
        a, span, nsz, units, als, sh, full = objs[name]
        if sh:
            rs = [r[:6] + (ptref(r[6]),) for r in full]
            r0, nr = len(runlist), len(rs)
            runlist.extend(rs)
        else:
            r0, nr = strided(units)
        ra, rspan, rnat, rsz = reg_as.get(name, (a, span, name, nsz))
        obj_rows.append((rnat, ra, rspan, rsz, 1 if region(a) == 'data' else 0, r0, nr, 1 if sh else 0, name))
    obj_rows.sort(key=lambda r: r[1])
    nat_rows = [(nm, a, n, d, ptref(pkey)) for nm, a, n, d, pkey in native]

    # what lies between the symbols: the cartridge's strings and tables
    # without a name, and the memory no symbol owns, objects of their own
    covered = sorted([(r[1], r[1] + r[2]) for r in obj_rows] + [(x[1], x[1] + 4 * x[2]) for x in native])
    gaps, cur = [], DATA_LO
    for lo, hi in covered:
        if hi <= cur or lo >= BSS_HI:
            continue
        if lo > cur:
            gaps.append((cur, lo))
        cur = max(cur, hi)
    if cur < BSS_HI:
        gaps.append((cur, BSS_HI))
    split = []
    for lo, hi in gaps:                 # (.data's gaps are lifted from the cartridge, .bss's are zero)
        if lo < BSS_LO < hi:
            split += [(lo, BSS_LO), (BSS_LO, hi)]
        else:
            split.append((lo, hi))
    gaps = split

    syms_h = 'ports/tgrally/platform/include/tgr_syms.h'
    lines = ['/* generated by ports/tgrally/tools/globals.py: the game\'s data, each symbol a native */',
             '/* object; the initialised ones are lifted from the ROM at start-up (platform/os/lift.c) */',
             '#include "%s"' % rel(syms_h, GEN), '', 'const TgrRun tgr_runs[] = {']
    lines += ['    {0x%X, 0x%X, %d, %d, %d, %d, %d},' % r for r in runlist]
    lines += ['    {0, 0, 0, 0, 0, 0, 0}', '};', '']
    lines += ['/* what a pointer points at: its layout, for the data lifted through it */',
              'const TgrPt tgr_pts[] = {', '    {0, 0, 0, 0, 0},']
    lines += ['    {%d, %d, %d, %d, %d},' % r for r in pt_rows]
    lines += ['};', '']
    lines += ['/* the objects: storage, aligned for anything the game keeps in them */']
    for rnat, ra, rspan, rsz, data, r0, nr, sh, name in obj_rows:
        if rnat != name or objs[name][4]:
            lines.append('extern unsigned char %s[];' % rnat)       # (defined in objects.s with its aliases)
        else:
            lines.append('unsigned char %s[%d] __attribute__((aligned(16)));' % (name, rsz))
    lines += ['', 'const TgrObj tgr_objs[] = {']
    lines += ['    {0x%08X, %d, %s, %d, %d, %d, %d, %d},' % (ra, rspan, rnat, rsz, data, r0, nr, sh)
              for rnat, ra, rspan, rsz, data, r0, nr, sh, name in obj_rows]
    lines += ['    {0, 0, 0, 0, 0, 0, 0, 0}', '};', 'const int tgr_nobjs = %d;' % len(obj_rows), '']
    lines += ['', '/* pointer variables and tables of pointers: native objects; the ROM\'s */',
              '/* original addresses in them become native pointers at start-up */']
    lines += ['void *%s[%d];' % (x[0], x[2]) for x in native]
    lines += ['const TgrNat tgr_natives[] = {']
    lines += ['    {%s, 0x%08X, %d, %d, %d},' % r for r in nat_rows]
    lines += ['    {0, 0, 0, 0, 0}', '};', 'const int tgr_nnatives = %d;' % len(native), '']
    lines += ['/* the data no symbol names: the gaps between the objects, one native object each */']
    for lo, hi in gaps:
        lines.append('unsigned char tgr_gap_%08X[%d] __attribute__((aligned(16)));' % (lo, (lo & 15) + hi - lo))
    lines += ['const TgrGap tgr_gaps[] = {']
    lines += ['    {0x%08X, %d, tgr_gap_%08X + %d, %d},' % (lo, hi - lo, lo, lo & 15, 1 if lo < BSS_LO else 0)
              for lo, hi in gaps]
    lines += ['    {0, 0, 0, 0}', '};', 'const int tgr_ngaps = %d;' % len(gaps), '']
    impl = implemented()
    fns = sorted(impl)
    lines += ['extern char %s[];' % impl[va] for va in fns]
    lines += ['const TgrFn tgr_fns[] = {'] + ['    {0x%08X, (void *)%s},' % (va, impl[va]) for va in fns] + \
             ['    {0, 0}', '};', 'const int tgr_nfns = %d;' % len(fns), '']
    open(os.path.join(GEN, 'tgr_syms.c'), 'w').write('\n'.join(lines))

    # C symbols carry a leading underscore on Mach-O and 32-bit Windows, not on x64 Windows or ELF
    us = '_' if any(x in NATIVE for x in ('apple', 'darwin')) or \
        (any(x in NATIVE for x in ('mingw', 'windows')) and not NATIVE.startswith('x86_64')) else ''
    macho = 'apple' in NATIVE or 'darwin' in NATIVE
    elf = not macho and not ('mingw' in NATIVE or 'windows' in NATIVE)

    def storage(sym, size, align):
        """assembler lines defining a zeroed global object (align: a power of two)"""
        if macho:
            return ['.globl %s%s' % (us, sym), '.zerofill __DATA,__bss,%s%s,%d,%d' % (us, sym, size, align)]
        out = ['.globl %s%s' % (us, sym), '.bss', '.p2align %d' % align]
        if elf:
            out.append('.type %s, @object' % sym)
        out += ['%s%s:' % (us, sym), '.space %d' % size]
        if elf:
            out.append('.size %s, %d' % (sym, size))
        return out
    if arena:                           # (there is no RDRAM arena: every name is a native object)
        sys.exit('globals: no native object for %s' % ', '.join('%s (%08X)' % (n, a) for n, a in arena))
    lines = ['/* generated by ports/tgrally/tools/globals.py: the game\'s objects that carry */',
             '/* other names (a name inside another object is an alias of it) */']
    for name in objs:
        if objs[name][4]:
            lines += storage(name, objs[name][2], 4)
            for al, off in objs[name][4]:
                lines += ['.globl %s%s' % (us, al), '%s%s = %s%s + 0x%X' % (us, al, us, name, off)]
    open(os.path.join(GEN, 'objects.s'), 'w').write('\n'.join(lines) + '\n')

    # every .data/.bss symbol's multi-byte units, for tools/lockstep.py to read
    # the port's memory back as the original's bytes
    import json
    json.dump([{'name': n, 'addr': a, 'size': z, 'units': u} for n, a, n0, u, z, nz, sh, fr in allunits],
              open(os.path.join(OUT, 'symunits.json'), 'w'))
    json.dump([{'name': nm, 'addr': a, 'count': n, 'units': []} for nm, a, n, d, pk in native if d],
              open(os.path.join(OUT, 'natunits.json'), 'w'))
    for nm, (u, off) in sorted(INSIDE.items()):
        if nm in decl:
            report.append('%s: not in the %s map; placed at %08X, +0x%X into the object at USA %08X'
                          % (nm, R.REGION, addr_of(nm, syms), off, u))
    open(os.path.join(OUT, 'globals.txt'), 'w').write('\n'.join(report) + '\n')
    print('globals: %d native objects, %d gaps, %d pointer tables, %d runs, %d notes (%s)' % (
        len(obj_rows), len(gaps), len(native), len(runlist), len(report),
        os.path.relpath(os.path.join(OUT, 'globals.txt'), ROOT)))


if __name__ == '__main__':
    main()
