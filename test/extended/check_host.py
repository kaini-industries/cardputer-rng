"""Supplementary deterministic host tests. Run from a built project root."""
import os
from pathlib import Path
from subprocess import run
import sys
from tempfile import TemporaryDirectory

HERE = Path(__file__).resolve().parent
LIB = Path(".pio/libdeps/cardputer-adv")
CRYPTO = LIB / "Crypto"
GFX = Path("lib/cardgfx/src")
STUBS = Path("test/host/stubs")
if not (LIB / 'M5Unified/src/utility/IMU_Class.inl').is_file():
    sys.exit('Run from the project root after pio run -e cardputer-adv.')
flags = [os.getenv('CXX','clang++'), '-std=c++20', '-O1', '-g', '-fsanitize=address,undefined',
         '-fno-sanitize-recover=all', '-fno-omit-frame-pointer', '-DESP32', '-DCARDGFX_USE_PSRAM=0']
if sys.platform.startswith("linux"):
    flags.append("-DHOST_BUILD")
includes = [STUBS,Path("src"),GFX,CRYPTO,LIB / "M5Cardputer/src"]
crypto = [CRYPTO / (unit+'.cpp') for unit in ('Crypto','Hash','SHA256')]
gfx = [s for s in sorted(GFX.glob('*.cpp')) if s.name!='cardgfx_hal.cpp']

def build(name, sources, extra=()):
    inc = ['-I'+str(p) for p in [*extra, *includes]]
    run([*flags,*inc,*sources,'-o',out/name], check=True)

with TemporaryDirectory(prefix='adv-extra-') as tmp:
    out = Path(tmp)
    build('games', [HERE/'games.cpp',*gfx])
    run([out/'games'],check=True)
    build('motion', [HERE/'motion/check.cpp',*crypto], [HERE/'motion',LIB/'M5Unified/src/utility'])
    run([out/'motion'],check=True)
    build('fixtures', [HERE/'fixtures.cpp','src/usb_export.cpp',*crypto])
    run([sys.executable, '-B',HERE/'compare.py'],cwd=out,check=True)
    flags.append('-funsigned-char')
    reader = LIB / 'M5Cardputer/src'
    drivers = [reader / (unit + '.cpp') for unit in ('M5Cardputer','utility/Keyboard/Keyboard',
               'utility/Keyboard/KeyboardReader/IOMatrix',
               'utility/Keyboard/KeyboardReader/TCA8418','utility/Adafruit_TCA8418/Adafruit_TCA8418')]
    extras = [reader,Path("test/host/keyboard_stubs")]
    objects = []
    for source in [*gfx,*crypto,Path('src/usb_export.cpp'),Path('src/pad_printer.cpp'),*drivers]:
        obj = out / (source.stem+'.o')
        run([*flags,*['-I'+str(p) for p in extras+includes],'-c',source,'-o',obj],check=True)
        objects.append(obj)
    for name in ('play','edge'):
        build(name,[HERE/(name+'.cpp'), *objects],extras)
    run([out/'play','1000'],check=True)
    run([out/'edge'],check=True)
    build('usb_pass',[HERE/'usb_pass.cpp',*objects],extras)
    for ms in (0,1,33,34,100,132,133,250,260,265,500):
        run([out/'usb_pass','slow',str(ms)],check=True)
    for op in ('N','G0','reset','setup'):
        for ms in (1,100):
            run([out/'usb_pass',op,str(ms)],check=True)
    for op in ('callback','callback-busy'):
        run([out/'usb_pass',op],check=True)
