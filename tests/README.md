# Tests

They run on the PC and use the real source files of the thermostat. Only what is around them is simulated.

    python tests/run.py                  all of them, about 5 minutes
    python tests/run.py screens wifi     only these

| Suite | Tests | Simulated |
|---|---|---|
| `screens` | All screens, the menu, knob, button and dimming | The display: the real LVGL draws, and the tests look at the pixels |
| `control` | Thermostat, schedule, modes, sensors, web pages | FreeRTOS, flash storage, sensors, web server |
| `homekit` | HomeKit, together with the thermostat | The same, and the HomeKit SDK |
| `wifi` | WiFi connection and setup | WiFi driver and provisioning manager |
| `floor` | Floor sensor driver, and the simulated floor sensor | I2C bus with the converter |
| `rtc` | Real-time clock driver, and setting the time from it | The chip with its EEPROM and supercap, I2C bus |
| `trend` | Recording of the trends, and their export | The flash, also with power cuts, and the clock |

Not tested: the real display, WiFi, Bluetooth, the relays, memory use, and pairing with a phone.

## What they need

- `gcc` and `g++` for Windows (MinGW-w64), in the PATH
- Python 3 with Pillow (`pip install pillow`)
- The firmware built once: that downloads LVGL and tells where ESP-IDF is (or set `IDF_PATH`)

Everything that is built or generated goes to `.cache/tests`, the full output of a run to `.cache/tests/log`.

The web pages can be tried in a browser, with the real code behind them:

    python tests/control/build.py
    python tests/control/harness.py serve

Set `SEED=30` before that to get 30 days of made-up trends.

## Testing the tests

`faults.py` plants one fault at a time in a copy of the code and sees whether a test notices.

    python tests/faults.py ring bar      only these groups
    python tests/faults.py -j 4          all of them, four at a time: about an hour and a half
    python tests/faults.py null          no fault at all: nothing may be caught

- `NOT CAUGHT`: a gap in the tests, unless the fault makes no difference (then add it to `KNOWN`)
- `NO MATCH`: the code has changed, so the text of the fault has to be changed too
- Many at a time make the PC slow, and the `control` and `hk` groups depend on time: run `null` as well
