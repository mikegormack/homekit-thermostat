"""Builds and runs the tests on the PC. See README.md.

    python tests/run.py                  all of them, a few minutes
    python tests/run.py screens wifi     only these
"""
import os
import re
import subprocess
import sys
import time

sys.dont_write_bytecode = True
import common  # noqa: E402

# name: what is run, one after the other
SUITES = {
    'screens': [['screens/build.py'], ['screens/test.py']],
    'control': [['control/build.py'], ['control/harness.py', 'test']],
    'homekit': [['control/build.py'], ['control/harness.py', 'homekit']],
    'wifi': [['wifi/build.py']],
    'floor': [['floor/build.py']],
    'trend': [['trend/build.py']],
    'rtc': [['rtc/build.py']],
}


def run(name):
    start, text = time.time(), ''
    for cmd in SUITES[name]:
        r = subprocess.run([sys.executable, '-W', 'ignore', common.TESTS + '/' + cmd[0]] + cmd[1:], capture_output=True, text=True,
                           encoding='utf-8', errors='replace', env=dict(os.environ, PYTHONIOENCODING='utf-8', TEST_DIR=''))
        text += r.stdout + r.stderr
        if r.returncode:
            break
    counts = re.findall(r'^(\d+) passed, (\d+) failed', text, re.M)
    passed, failed = sum(int(p) for p, _ in counts), sum(int(f) for _, f in counts)
    ok = r.returncode == 0 and passed > 0 and not failed
    print('%-8s %5d passed, %d failed  %4.0f s  %s' % (name, passed, failed, time.time() - start, '' if ok else '<-- FAILED'), flush=True)
    if not ok:
        lines = [line for line in text.splitlines() if line.startswith('FAIL')] or text.splitlines()[-15:]
        print('\n'.join('    ' + line[:300] for line in lines[:30]))
    common.write(common.out('log') + '/%s.txt' % name, text)
    return ok


def main():
    names = sys.argv[1:] or list(SUITES)
    unknown = [n for n in names if n not in SUITES]
    if unknown:
        sys.exit('Unknown: %s. There are: %s' % (' '.join(unknown), ' '.join(SUITES)))
    sys.stdout.reconfigure(encoding='utf-8', errors='replace')
    results = [run(n) for n in names]
    print('All passed' if all(results) else 'FAILED. The full output is in .cache/tests/log')
    sys.exit(0 if all(results) else 1)


if __name__ == '__main__':
    main()
