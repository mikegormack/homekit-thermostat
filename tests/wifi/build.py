"""Runs the real app_wifi_handler.cpp against a simulated Wi-Fi driver and provisioning manager."""
import os, sys
sys.dont_write_bytecode = True
sys.path.insert(0, os.path.dirname(os.path.dirname(os.path.abspath(__file__))))
import common
import subprocess
B = os.path.dirname(os.path.abspath(__file__)).replace('\\', '/'); O = common.out('wifi'); R = common.ROOT + '/'


def prepare():
    import stubs
    stubs.make()
    common.compile(['gcc', '-c', '-O1', '-I' + R + 'components/qrcodegen', R + 'components/qrcodegen/qrcodegen.c', '-o', O + '/qr.o'])


def command(source, test, exe, *flags):
    return ['g++', '-std=c++20', '-O1', *flags, '-D_POSIX_THREAD_SAFE_FUNCTIONS', '-I' + O + '/stub', '-I' + R + 'main', '-I' + R + 'components/qrcodegen',
            source, B + '/' + test, O + '/qr.o', '-static', '-lpthread', '-o', exe]


if __name__ == '__main__':
    prepare()
    for test, args in (('test.cpp', [[]]), ('boot.cpp', [[], ['x']])):
        exe = O + '/' + test[:-4] + '.exe'
        common.compile(command(R + 'main/app_wifi_handler.cpp', test, exe, '-g', '-w'))
        for a in args:
            r = subprocess.run([exe] + a, capture_output=True, text=True, timeout=300)
            print(r.stdout, end='')
            if r.returncode:
                sys.exit(1)
