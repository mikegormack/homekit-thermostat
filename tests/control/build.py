"""Builds the real thermostat, web page and HomeKit code for the PC: host.exe, driven by harness.py."""
import os, sys
sys.dont_write_bytecode = True
sys.path.insert(0, os.path.dirname(os.path.dirname(os.path.abspath(__file__))))
import common
import subprocess
B = os.path.dirname(os.path.abspath(__file__)).replace('\\', '/'); O = common.out('control'); R = common.ROOT + '/'
SOURCES = ['main/HomeKit.cpp', 'main/ThermostatControl.cpp', 'main/ControlServer.cpp', 'main/EventLog.cpp', 'main/TrendLog.cpp', 'main/FanControl.cpp', 'main/TrendPage.cpp', 'main/Timezones.cpp', 'components/thermostat/thermostat.cpp']


def command(sources, exe, *flags):
    inc = [O + '/stub', common.cjson(), R + 'main', *(R + 'components/%s/include' % c for c in ('thermostat', 'bme280', 'floor_sensor')), R + 'components/qrcodegen']
    return ['g++', '-std=c++17', '-O1', *flags, '-include', O + '/pre.h', *('-I' + i for i in inc), '-I' + common.TESTS + '/trend', B + '/host.cpp', B + '/fakehap.cpp', common.TESTS + '/trend/flash.cpp', *sources,
            O + '/cJSON.o', O + '/qr.o', O + '/payload.o', '-static', '-lpthread', '-o', exe]


def prepare():
    import stubs
    stubs.make()
    sdk = R + 'homekit-sdk/components/homekit/esp_hap_core/src'
    common.compile(['gcc', '-c', '-O1', '-I' + common.cjson(), common.cjson() + '/cJSON.c', '-o', O + '/cJSON.o'])
    common.compile(['gcc', '-c', '-O1', '-I' + R + 'components/qrcodegen', R + 'components/qrcodegen/qrcodegen.c', '-o', O + '/qr.o'])
    common.compile(['gcc', '-c', '-O1', '-w', '-I' + O + '/stub/hapsdk', '-I' + sdk + '/priv_includes', sdk + '/esp_hap_setup_payload.c', '-o', O + '/payload.o'])


if __name__ == '__main__':
    prepare()
    common.compile(command([R + s for s in SOURCES], O + '/host.exe', '-g', '-w'))
