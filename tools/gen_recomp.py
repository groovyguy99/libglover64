"""Copy N64Recomp output into gen/ for libglover64.
- functions listed in OVERRIDES are renamed glover64_orig_<name> (the library supplies its own <name>)
- pure spin loops (a backward branch whose loop body has no store and no call: waiting for a flag another
  thread sets) get g64_spin_yield() before the backward branch, so the cooperative scheduler can run that thread
- writes gen/glover64_lookup.c: sorted {vram, func} table for indirect calls
Usage: python tools/gen_recomp.py recomp/RecompiledFuncs gen"""
import os, re, sys, glob

OVERRIDES = [
    "func_801C62B0",  # osGetCount (reads CP0 Count, stubbed by the recompiler)
    # save requests that busy-wait for the save worker thread (src/glover64_patches.c)
    "func_80132A30", "func_80132B08", "func_80132B5C", "func_80132BB0", "func_80132C04",
    "func_80132C58", "func_80132CAC", "func_80132D00", "func_80132D54", "func_80132DA8",
    "func_801793DC",  # non-positional sounds (menus, jingles)
    "func_801C08E4",  # MusStartEffect2, every sound effect start (logged with G64_SNDLOG)
    "func_80178134", "func_801783A8", "func_80178760",  # positional sounds: only Glover and the ball are heard (src/glover64_audio.c)
    "func_80173CE8",  # gameplay input-lock timer extend (debug logging of who holds the lock)
    "func_8012AE8C",  # cameo (cutscene) update (debug logging of running instructions)
    "func_801437E4",  # draw one object (records which display-list commands belong to Glover and the ball)
    "func_8015B524",  # ground query (host collision, src/glover64_collision.c)
    "func_80157708",  # sphere-vs-level response (host collision)
]
# Jump tables the recompiler did not recognise (it emitted an indirect call for the `jr`): function name ->
# (address of the jr, register, table address, entry count). The table is read from the ROM and the jr becomes a
# switch that jumps to the case labels inside the same function.
JUMP_TABLES = {
    "func_80110598": (0x80110D14, 2, 0x80100290, 6),  # main menu: per-option layout loop (table in the boot segment)
}
ROM_PATH = os.path.join(os.path.dirname(__file__), '..', 'recomp', 'glover.us.z64')
def rom_word(vram):
    rom = open(ROM_PATH, 'rb').read()
    off = 0x1000 + vram - 0x80100000 if vram < 0x8010C920 else 0xD920 + vram - 0x8010C920
    return int.from_bytes(rom[off:off + 4], 'big')
def fix_jump_table(body, name):
    jr, reg, table, count = JUMP_TABLES[name]
    targets = [rom_word(table + 4 * i) for i in range(count)]
    for t in targets:
        lab = 'L_%08X' % t
        if ('\n%s:' % lab) in body: continue
        k = body.rfind('    // 0x%08X: ' % t)
        if k < 0: sys.exit('%s: jump target %08X not found' % (name, t))
        body = body[:k] + lab + ':\n' + body[k:]
    m = re.search(r'    // 0x%08X: jr[^\n]*\n(?:.*\n)*?\s*LOOKUP_FUNC\(ctx->r%d\)\(rdram, ctx\);\n\s*return;\n' % (jr, reg), body)
    if not m: sys.exit('%s: jr at %08X not found' % (name, jr))
    sw = '    switch ((uint32_t)ctx->r%d) {\n' % reg
    sw += ''.join('        case 0x%08X: goto L_%08X;\n' % (t, t) for t in targets)
    sw += '        default: switch_error(__func__, 0x%08X, 0x%08X);\n    }\n' % (jr, table)
    return body[:m.start()] + m.group(0).split('LOOKUP_FUNC')[0].rstrip(' ') + sw + body[m.end():]

SECTION_BASES = [0x8010C920, 0x80100000]  # .text, .entry (array order in recomp_overlays.inl)

src, dst = sys.argv[1], sys.argv[2]
os.makedirs(dst, exist_ok=True)
for f in glob.glob(os.path.join(dst, 'funcs_*.c')): os.remove(f)
renamed = set()
spins = []
STORE = re.compile(r'MEM_[WHB]\([^)]*\) =|\(rdram, ctx\);|LOOKUP_FUNC|do_break')
# A spin loop only reloads values: every assignment in it is a load from memory or an upper-immediate constant.
SPIN_OK = re.compile(r'^\s*ctx->r\d+ = (MEM_[A-Z]+\(ctx->r\d+, [-0-9XA-F]+\)|S32\(0X[0-9A-F]+ << 16\)|ADD32\(0, -?0X[0-9A-F]+\));$')
# Calls that only read state (so a loop around them is still a wait for another thread).
PURE_CALLS = [
    "func_801C0C1C",  # alCSPGetState: waits for the audio thread to stop the sequence
    "func_801C0B00",  # counts sound channels still playing: waits for the audio thread to fade them out
]
def is_spin(loop):
    for c in PURE_CALLS: loop = loop.replace('%s(rdram, ctx);' % c, '')
    if STORE.search(loop): return False
    # The branch's delay slot (after the last `if (`) only sets a register; it does not change the wait.
    k = loop.rfind('if (')
    if k >= 0: loop = loop[:k]
    consts = set()
    for line in loop.splitlines():
        if ' = ' not in line or line.strip().startswith('//'): continue
        m = SPIN_OK.match(line)
        if not m: return False
        dst = re.match(r'\s*ctx->(r\d+)', line).group(1)
        if not m.group(1).startswith('MEM_'): consts.add(dst); continue
        # A load must address a fixed variable (its base set by lui in the loop): a list walk reloads its
        # own pointer and is not waiting for anything.
        base = re.search(r'\(ctx->(r\d+),', m.group(1)).group(1)
        if base not in consts: return False
    return True
def patch_spins(s):
    def fix_func(body, name):
        labels = {m.group(1): m.end() for m in re.finditer(r'^(L_[0-9A-F]+):', body, re.M)}
        res, last = [], 0
        for g in re.finditer(r'goto (L_[0-9A-F]+);', body):
            lab = g.group(1)
            if lab in labels and labels[lab] < g.start() and is_spin(body[labels[lab]:g.start()]):
                res.append(body[last:g.start()]); res.append('{ g64_spin_at(0x%s); goto %s; }' % (lab[2:], lab)); last = g.end()
                spins.append('%s %s' % (name, lab))
        res.append(body[last:])
        return ''.join(res)
    parts = re.split(r'(RECOMP_FUNC void \w+\(uint8_t\* rdram, recomp_context\* ctx\) \{)', s)
    for i in range(1, len(parts), 2):
        name = re.search(r'void (\w+)\(', parts[i]).group(1)
        parts[i + 1] = fix_func(parts[i + 1], name)
        if name in JUMP_TABLES: parts[i + 1] = fix_jump_table(parts[i + 1], name)
    return ''.join(parts)
for f in sorted(glob.glob(os.path.join(src, 'funcs_*.c'))):
    s = open(f, encoding='utf8').read()
    for name in OVERRIDES:
        hdr = 'RECOMP_FUNC void %s(uint8_t* rdram, recomp_context* ctx) {' % name
        if hdr in s:
            s = s.replace(hdr, 'RECOMP_FUNC void glover64_orig_%s(uint8_t* rdram, recomp_context* ctx) {' % name)
            renamed.add(name)
    s = patch_spins(s)
    open(os.path.join(dst, os.path.basename(f)), 'w', encoding='utf8').write(s)
missing = set(OVERRIDES) - renamed
if missing: sys.exit('override not found: %s' % ', '.join(sorted(missing)))
h = open(os.path.join(src, 'funcs.h'), encoding='utf8').read()
extra = 'void g64_spin_yield(void);\nvoid g64_spin_at(uint32_t where);\n' +''.join('void glover64_orig_%s(uint8_t* rdram, recomp_context* ctx);\n' % n for n in OVERRIDES)
h = h.replace('#ifdef __cplusplus\n}', extra + '#ifdef __cplusplus\n}', 1) if '#ifdef __cplusplus\n}' in h else h + extra
open(os.path.join(dst, 'funcs.h'), 'w', encoding='utf8').write(h)

inl = open(os.path.join(src, 'recomp_overlays.inl'), encoding='utf8').read()
entries = []
arrays = re.split(r'static FuncEntry \w+\[\] = \{', inl)[1:]
assert len(arrays) == len(SECTION_BASES), len(arrays)
for base, body in zip(SECTION_BASES, arrays):
    body = body.split('};', 1)[0]
    for m in re.finditer(r'\{ \.func = (\w+), \.offset = (0x[0-9A-Fa-f]+)', body):
        entries.append((base + int(m.group(2), 16), m.group(1)))
entries.sort()
with open(os.path.join(dst, 'glover64_lookup.c'), 'w', encoding='utf8') as o:
    o.write('#include "recomp.h"\n#include "funcs.h"\n#include "glover64_internal.h"\n')
    o.write('const Glover64FuncEntry glover64_func_table[] = {\n')
    for v, n in entries:
        o.write('    {0x%08X, %s},\n' % (v, n))
    o.write('};\nconst size_t glover64_func_count = %d;\n' % len(entries))
print(len(entries), 'functions,', len(renamed), 'overrides,', len(spins), 'spin loops:', ' '.join(spins))
