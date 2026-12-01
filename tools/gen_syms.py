"""Build recomp/glover.us.syms.toml from the Glover decomp's symbol_addrs.txt (verified function boundaries)
and the libultra names identified in its docs/library-candidates.md."""
import re, os
D = r'C:\Users\Administrator\Music\glover-1.0.0'
base = os.path.dirname(os.path.abspath(__file__)) + '/..'
names = {}
for m in re.finditer(r'^\| `func_([0-9A-F]{8})` \| `([A-Za-z_0-9]+)`', open(D + '/docs/library-candidates.md', encoding='utf-8').read(), re.M):
    names.setdefault(int(m.group(1), 16), m.group(2))
funcs = []
for line in open(D + '/symbol_addrs.txt', encoding='utf-8'):
    m = re.match(r'\s*(\w+)\s*=\s*0x([0-9A-Fa-f]+);.*type:func.*size:0x([0-9A-Fa-f]+)', line)
    if m: funcs.append((int(m.group(2), 16), int(m.group(3), 16), m.group(1)))
funcs.sort()
seen = set(); out = ['[[section]]', 'name = ".text"', 'rom = 0x0000D920', 'vram = 0x8010C920',
                     'size = 0x%X' % (0x801D41D0 - 0x8010C920), '', 'functions = [']
used = set()
for a, l, n in funcs:
    nm = names.get(a, n)
    if nm in used: nm = 'func_%08X' % a
    used.add(nm)
    out.append('    { name = "%s", vram = 0x%08X, size = 0x%X },' % (nm, a, l))
out.append(']')
out += ['', '[[section]]', 'name = ".entry"', 'rom = 0x00001000', 'vram = 0x80100000', 'size = 0x40', '',
        'functions = [', '    { name = "entrypoint", vram = 0x80100000, size = 0x40 },', ']']
open(base + '/recomp/glover.us.syms.toml', 'w').write('\n'.join(out) + '\n')
print(len(funcs), 'functions,', sum(1 for a, _, _ in funcs if a in names), 'named')
