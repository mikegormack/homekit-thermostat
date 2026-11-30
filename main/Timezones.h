#pragma once

// Fixed list of selectable timezones (index is stored in NVS "storage"/"tz_idx").
int         timezone_count();
const char *timezone_name(int idx);
const char *timezone_posix(int idx);

int  timezone_load();         // saved index, 0 if none
void timezone_init();         // set TZ from the saved index, call once after nvs_flash_init()
bool timezone_apply(int idx); // set TZ and save; false if it could not be saved
int  timezone_current();      // index in use; does not touch NVS
