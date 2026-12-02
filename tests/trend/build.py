"""Runs the real trend recorder on a simulated flash partition and clock."""
import os, sys
sys.dont_write_bytecode = True
sys.path.insert(0, os.path.dirname(os.path.dirname(os.path.abspath(__file__))))
import common
import subprocess
B = os.path.dirname(os.path.abspath(__file__)).replace('\\', '/'); O = common.out('trend'); R = common.ROOT + '/'


def sectors():
    """of the partition in partitions.csv"""
    rows = [[c.strip() for c in l.split(',')] for l in common.source('partitions.csv').splitlines() if not l.startswith('#')]
    size = next(r[4] for r in rows if r[0] == 'trend')
    return int(size[:-1]) * 1024 // 4096 if size.endswith('K') else int(size, 0) // 4096


def prepare():
    sys.path.insert(0, common.TESTS + '/control'); import stubs; sys.path.pop(0)
    stubs.make()


def run(src, exe, *flags):
    c = common.out('control')
    inc = [c + '/stub', R + 'main', *(R + 'components/%s/include' % x for x in ('thermostat', 'bme280', 'floor_sensor'))]
    r = subprocess.run(['g++', '-std=c++17', '-O1', '-g', '-Wall', '-Wextra', '-include', c + '/pre.h', *flags, '-DSECTORS=%d' % sectors(), *('-I' + i for i in inc),
                        src, B + '/test.cpp', B + '/flash.cpp', '-static', '-lpthread', '-o', exe], capture_output=True, text=True)
    if r.returncode or 'TrendLog' in r.stderr: print(r.stderr)
    if r.returncode: return None
    return subprocess.run([exe], capture_output=True, text=True, timeout=120)


if __name__ == '__main__':
    prepare(); t = run(R + 'main/TrendLog.cpp', O + '/test.exe')
    if not t: sys.exit(1)
    print(t.stdout); sys.exit(t.returncode)
