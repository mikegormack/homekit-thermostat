// A simulated flash partition: a write can only clear bits, an erase works on whole sectors, and the power can be cut.
#pragma once
#include <cstdint>
#include <cstring>
#include <mutex>
#include <vector>
#include "esp_partition.h"

struct Flash
{
    esp_partition_t      part{};
    bool                 there = true;
    std::vector<uint8_t> data;
    std::vector<int>     erases;
    int                  writes = 0, set_bits = 0, outside = 0, fail_write = 0, fail_erase = 0, fail_read = 0, fail_data = 0;
    long                 power = -1;  // bytes that can still be changed, -1 = no limit
    std::recursive_mutex m;

    void make(int sectors, uint8_t fill = 0xFF)
    {
        data.assign(sectors * 4096, fill);
        erases.assign(sectors, 0);
        part.size = (uint32_t)data.size();
    }
    void put(size_t at, uint8_t v)
    {
        if (power == 0) return;
        if (power > 0) power--;
        data[at] = v;
    }
};
extern Flash g_flash;
