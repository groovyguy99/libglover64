"""One-time setup: makes everything the build needs from your own ROM.

Usage: python tools/setup.py <path to your ROM>

What it does, in order:
1. Reads the ROM (.z64, .n64 or .v64 byte order), checks it is the supported version, and saves a big-endian
   copy where the recompiler config expects it.
2. Gets N64Recomp: uses the N64RECOMP environment variable if it points at N64Recomp.exe, otherwise clones the
   tested N64Recomp commit into .deps/ and builds it (needs git and Visual Studio, see tools/vsenv.bat).
3. Runs the steps listed in recomp/setup.json (N64Recomp and the repo's own generator scripts).

After it finishes, run build.bat. The settings for this repository are in recomp/setup.json."""
import hashlib, json, os, subprocess, sys

ROOT = os.path.abspath(os.path.join(os.path.dirname(__file__), '..'))
N64RECOMP_URL = 'https://github.com/N64Recomp/N64Recomp.git'
N64RECOMP_COMMIT = '598ce2080004a5672d604dceadbda436045307b7'


def fail(msg):
    print('setup: ' + msg)
    sys.exit(1)


def to_big_endian(data):
    magic = data[:4]
    if magic == b'\x80\x37\x12\x40':  # .z64
        return data
    if magic == b'\x37\x80\x40\x12':  # .v64, 16-bit byte swapped
        out = bytearray(data)
        out[0::2], out[1::2] = data[1::2], data[0::2]
        return bytes(out)
    if magic == b'\x40\x12\x37\x80':  # .n64, 32-bit little endian
        out = bytearray(len(data))
        for i in range(4):
            out[i::4] = data[3 - i::4]
        return bytes(out)
    fail('this file does not look like an N64 ROM')


def run(cmd, cwd):
    print('setup: running ' + ' '.join(cmd))
    if subprocess.call(cmd, cwd=cwd) != 0:
        fail('this step failed: ' + ' '.join(cmd))


def vsenv(args, cwd):
    run(['cmd', '/c', os.path.join(ROOT, 'tools', 'vsenv.bat')] + args, cwd)


def get_n64recomp():
    exe = os.environ.get('N64RECOMP')
    if exe:
        if not os.path.isfile(exe):
            fail('N64RECOMP is set but does not point at a file: ' + exe)
        return exe
    src = os.path.join(ROOT, '.deps', 'N64Recomp')
    exe = os.path.join(src, 'build', 'N64Recomp.exe')
    if os.path.isfile(exe):
        return exe
    if not os.path.isdir(os.path.join(src, '.git')):
        run(['git', 'clone', N64RECOMP_URL, src], ROOT)
    run(['git', 'checkout', '-q', N64RECOMP_COMMIT], src)
    run(['git', 'submodule', 'update', '--init', '--recursive'], src)
    vsenv(['cmake', '-S', '.', '-B', 'build', '-G', 'Ninja', '-DCMAKE_BUILD_TYPE=Release',
           '-DCMAKE_C_COMPILER=clang-cl', '-DCMAKE_CXX_COMPILER=clang-cl'], src)
    vsenv(['cmake', '--build', 'build', '--target', 'N64RecompCLI', 'RSPRecomp'], src)
    if not os.path.isfile(exe):
        fail('N64Recomp did not build')
    return exe


def main():
    if len(sys.argv) != 2:
        print(__doc__)
        sys.exit(1)
    cfg = json.load(open(os.path.join(ROOT, 'recomp', 'setup.json')))
    rom = to_big_endian(open(sys.argv[1], 'rb').read())
    sha1 = hashlib.sha1(rom).hexdigest()
    if sha1 not in cfg['rom_sha1']:
        fail('this ROM is not the supported version (%s). SHA-1 was %s, expected %s.'
             % (cfg['rom_name'], sha1, ' or '.join(cfg['rom_sha1'])))
    dest = os.path.join(ROOT, cfg['rom_copy'])
    os.makedirs(os.path.dirname(dest), exist_ok=True)
    open(dest, 'wb').write(rom)
    print('setup: ROM is ' + cfg['rom_name'] + ', saved to ' + cfg['rom_copy'])

    tools = {'n64recomp': None, 'rsprecomp': None, 'python': sys.executable}
    for step in cfg['steps']:
        cmd = list(step['run'])
        if cmd[0] in ('n64recomp', 'rsprecomp'):
            if tools['n64recomp'] is None:
                tools['n64recomp'] = get_n64recomp()
                tools['rsprecomp'] = os.path.join(os.path.dirname(tools['n64recomp']), 'RSPRecomp.exe')
        if cmd[0] in tools:
            cmd[0] = tools[cmd[0]]
        run(cmd, os.path.join(ROOT, step.get('cwd', '.')))
    print('setup: done. Now run build.bat.')


if __name__ == '__main__':
    main()
