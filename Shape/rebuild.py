"""Reproduce the optional Kerosene Garment Deformation build using Zig 0.14.1.
Use a clean checkout of ACDevkit/Kerosene ed2c0613067c97b11d9ae04e0d80580c20121819 (0.12.1-alpha).
Usage: python3 rebuild.py /path/to/Kerosene /path/to/new_build_directory
"""
from concurrent.futures import ThreadPoolExecutor
from pathlib import Path
import os
import shutil
import subprocess
import sys

if len(sys.argv)!=3:
    raise SystemExit(__doc__)
base=Path(sys.argv[1]).resolve()
dest=Path(sys.argv[2]).resolve()
if not (base/'src'/'version.h').exists() or dest==base or base in dest.parents:
    raise SystemExit('Use the source root and a new, separate build folder.')
dest.mkdir(parents=True,exist_ok=False)
here=Path(__file__).resolve().parent
zig=os.environ.get('ZIG','zig')

def run(*args):
    subprocess.run(args,check=True,cwd=dest)

for folder in ('src','include','sdk'):
    shutil.copytree(base/folder,dest/folder)
run('git','apply','--check',str(here/'shape.patch'))
run('git','apply',str(here/'shape.patch'))
shutil.copy(here/'garment_deform.h',dest/'src')
shutil.copy(here/'garment_runtime.h',dest/'src')
shutil.copy(here.parent/'source'/'visual_link.h',dest/'src')
# Clang on 64-bit Windows also supports Microsoft's structured exceptions.
# Retain the same guarded paths as the original Windows MSVC build.
for pat in ('*.cpp','*.h'):
    for f in (dest/'src').rglob(pat):
        prev=f.read_bytes()
        changed=prev.replace(b'defined(_MSC_VER)',b'(defined(_MSC_VER) || (defined(__clang__) && defined(__MINGW32__)))')
        changed=changed.replace(b'#ifdef _MSC_VER',b'#if defined(_MSC_VER) || (defined(__clang__) && defined(__MINGW32__))')
        if changed!=prev: f.write_bytes(changed)

(dest/'obj').mkdir()
run(zig,'dlltool','-m','i386:x86-64','-d','sdk/vicehook/ViceHook.def','-l','obj/ViceHook.lib')
def compile_one(f):
    obj='obj/'+f.stem+'.o'
    run(zig,'c++','-fms-extensions','-fno-sanitize=all','-D_CRT_SECURE_NO_WARNINGS','-target',
        'x86_64-windows-gnu','-std=c++17','-I','sdk/vicehook/inc','-I','src','-O2','-g0',
        '-c','src/'+f.name,'-o',obj)
    return obj

with ThreadPoolExecutor(max_workers=4) as pool:
    objects=list(pool.map(compile_one,sorted((dest/'src').glob('*.cpp'))))
run(zig,'c++','-target','x86_64-windows-gnu','-shared','-O2','-s','-o','Kerosene.dll',
    *objects,'src/Kerosene.rc','obj/ViceHook.lib','-luser32','-lgdi32','-lhid','-lsetupapi','-lwinhttp','-ladvapi32')
binary=(dest/'Kerosene.dll').read_bytes()
if b'KEROSENE-VERSION:0.12.1-alpha+bn6:' not in binary or 'BathroomVisual06'.encode('utf-16-le') not in binary:
    raise SystemExit('Companion version or add-on missing.')
if any(tag in binary for tag in (b'SendInput',b'PrintWindow',b'StretchBlt')):
    raise SystemExit('Expected standard release configuration.')
shutil.copyfile(dest/'Kerosene.dll',dest/'Kerosene.asi')
print('Built',dest/'Kerosene.asi')
