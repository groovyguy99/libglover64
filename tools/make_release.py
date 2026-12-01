"""Builds the Windows release: the library DLL, its import library and header, and the state maker (if the library needs one), linked to the
static C runtime so they run without the Visual C++ redistributable. Usage: python tools/make_release.py <version>
Writes dist/<name>-<version>-windows-x64.zip."""
import json, os, shutil, subprocess, sys, zipfile
from pathlib import Path

root = Path(__file__).resolve().parent.parent
cfg = json.loads((root / 'recomp' / 'release.json').read_text())
version = sys.argv[1]
build = root / 'build_release'
env_bat = str(root / 'tools' / 'vsenv.bat')
def run(*a): subprocess.run(['cmd', '/c', env_bat, *a], check=True, cwd=root)
run('cmake', '-S', str(root), '-B', str(build), '-G', 'Ninja', '-DCMAKE_BUILD_TYPE=Release', '-DCMAKE_C_COMPILER=clang-cl',
    '-DCMAKE_CXX_COMPILER=clang-cl', '-DCMAKE_MSVC_RUNTIME_LIBRARY=MultiThreaded', '-DCMAKE_POLICY_DEFAULT_CMP0091=NEW')
run('cmake', '--build', str(build), '--target', cfg['library'], *([cfg['statemaker']] if cfg.get('statemaker') else []))

name = f"{cfg['name']}-{version}-windows-x64"
out = root / 'dist' / name
shutil.rmtree(out, ignore_errors=True)
(out / 'include').mkdir(parents=True)
for f in [cfg['library'] + '.dll', cfg['library'] + '.lib'] + ([cfg['statemaker'] + '.exe'] if cfg.get('statemaker') else []):
    shutil.copy(build / f, out / f)
for h in cfg['headers']: shutil.copy(root / h, out / 'include' / Path(h).name)
shutil.copy(root / 'LICENSE', out / 'LICENSE') if (root / 'LICENSE').exists() else None
(out / 'README.txt').write_text(cfg['readme'].replace('{version}', version), newline='\r\n')
z = root / 'dist' / (name + '.zip')
with zipfile.ZipFile(z, 'w', zipfile.ZIP_DEFLATED) as zf:
    for f in sorted(out.rglob('*')):
        if f.is_file(): zf.write(f, Path(name) / f.relative_to(out))
print(z)
