"""Paths shared by the tests. Everything that is built or generated goes to .cache/tests, not next to the sources."""
import glob
import json
import os
import subprocess
import sys

TESTS = os.path.dirname(os.path.abspath(__file__)).replace('\\', '/')
ROOT = os.path.dirname(TESTS)
OUT = ROOT + '/.cache/tests'


def out(*parts):
    path = '/'.join((OUT,) + parts)
    os.makedirs(path, exist_ok=True)
    return path


def write(path, text):
    os.makedirs(os.path.dirname(path), exist_ok=True)
    with open(path, 'w', encoding='utf-8', newline='\n') as f:
        f.write(text)


def source(path):
    with open(ROOT + '/' + path, encoding='utf-8', newline='') as f:
        return f.read().replace('\r\n', '\n')


def idf_path():
    """Only for cJSON, which is a part of ESP-IDF: from IDF_PATH, or where the last firmware build found it."""
    paths = [os.environ.get('IDF_PATH', '')]
    for f in (ROOT + '/build/project_description.json', *glob.glob(ROOT + '/.cache/*/project_description.json')):
        if os.path.exists(f):
            with open(f, encoding='utf-8') as d:
                paths.append(json.load(d).get('idf_path', ''))
    for p in paths:
        if p and os.path.exists(p + '/components/json/cJSON/cJSON.c'):
            return p.replace('\\', '/')
    sys.exit('ESP-IDF not found: set IDF_PATH, or build the firmware once')


def cjson():
    return idf_path() + '/components/json/cJSON'


def lvgl():
    p = ROOT + '/managed_components/lvgl__lvgl/'
    if not os.path.exists(p + 'src'):
        sys.exit('LVGL not found: build the firmware once, which downloads it')
    return p


def compile(cmd, **kw):
    """Runs a compiler; shows what it says and stops if it fails."""
    r = subprocess.run(cmd, capture_output=True, text=True, **kw)
    if r.returncode:
        sys.exit(' '.join(cmd)[:200] + '\n' + r.stderr)
    return r.stderr
