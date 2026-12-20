"""Build the real Access.cpp with host HTTP, clock, Wi-Fi and flash adapters."""
import os
from pathlib import Path
import shutil
import subprocess
import tempfile

HERE = Path(__file__).resolve().parent
FW = HERE.parents[1] / 'firmware'


def test_access():
    core = Path(os.environ.get('PLATFORMIO_CORE_DIR', Path.home() / '.platformio'))
    ssl = core / 'packages/framework-arduinoespressif8266/tools/sdk/ssl/bearssl'
    json_dir = FW / '.pio/libdeps/uart_full/ArduinoJson/src'
    if not json_dir.is_dir() or not (ssl / 'inc/bearssl.h').is_file():
        raise SystemExit('Build uart_full with tools/build.py --check first')
    with tempfile.TemporaryDirectory() as tmp:
        folder = Path(tmp)
        for name in ('ESP8266WebServer', 'ESP8266WiFi', 'LittleFS', 'flash_hal', 'pgmspace'):
            (folder / (name + '.h')).touch()
        (folder / 'bearssl').mkdir()
        (folder / 'bearssl/bearssl.h').write_text('#include <bearssl.h>\n')
        includes = [folder, HERE, FW / 'src', json_dir, ssl / 'inc', ssl / 'src']
        sources = [ssl / 'src' / (f + '.c') for f in
                   ('hash/sha2small', 'mac/hmac', 'codec/dec32be', 'codec/enc32be')]
        macros = ['PROGMEM=', 'memcpy_P=memcpy', 'BR_USE_UNIX_TIME=0']
        binary = folder / 'access.exe'
        if shutil.which('cl'):
            (folder / 'alloca.h').write_text('#include <malloc.h>\n')
            common = ['cl', '/nologo', '/O2'] + ['/I' + str(d) for d in includes]
            common += ['/D' + m for m in macros]
            compile_c = common + ['/c', '/std:c11']
            link = common + ['/EHsc', '/std:c++17', '/Fe:' + str(binary)]
            suffix = '.obj'
        else:
            common = ['-O2'] + ['-I' + str(d) for d in includes] + ['-D' + m for m in macros]
            compile_c = ['cc', '-c'] + common
            link = ['c++', '-std=c++17', '-o', binary] + common
            suffix = '.o'
        subprocess.run(compile_c + sources, cwd=folder, check=True)
        subprocess.run(link + [HERE / 'run.cpp', *folder.glob('*' + suffix)], cwd=folder, check=True)
        subprocess.run([binary], cwd=folder, check=True)


if __name__ == '__main__':
    test_access()
