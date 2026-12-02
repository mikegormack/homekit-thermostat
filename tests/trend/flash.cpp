#include "flash.h"
Flash g_flash;

const esp_partition_t *esp_partition_find_first(esp_partition_type_t type, esp_partition_subtype_t sub, const char *label)
{
    return g_flash.there && type == ESP_PARTITION_TYPE_DATA && sub == ESP_PARTITION_SUBTYPE_ANY && !strcmp(label, "trend") ? &g_flash.part : nullptr;
}
static bool bad(size_t at, size_t n)
{
    if (at + n <= g_flash.data.size()) return false;
    g_flash.outside++;
    return true;
}
esp_err_t esp_partition_read(const esp_partition_t *, size_t at, void *p, size_t n)
{
    std::lock_guard<std::recursive_mutex> l(g_flash.m);
    if (bad(at, n)) return ESP_FAIL;
    memcpy(p, &g_flash.data[at], n);  // also if it fails: then it must not be used
    return at / 4096 + 1 == (size_t)(n > 16 && g_flash.fail_data ? g_flash.fail_data : g_flash.fail_read) ? ESP_FAIL : ESP_OK;
}
esp_err_t esp_partition_write(const esp_partition_t *, size_t at, const void *p, size_t n)
{
    std::lock_guard<std::recursive_mutex> l(g_flash.m);
    if (bad(at, n)) return ESP_FAIL;
    if (g_flash.fail_write)
    {
        g_flash.fail_write--;
        if (n == 12) g_flash.data[at] &= ((const uint8_t *)p)[0], g_flash.data[at + 5] = 0;  // a record has been written in part
        return ESP_FAIL;
    }
    g_flash.writes++;
    for (size_t i = 0; i < n; i++)
    {
        uint8_t v = ((const uint8_t *)p)[i];
        if (g_flash.power != 0 && (v & ~g_flash.data[at + i])) g_flash.set_bits++;
        g_flash.put(at + i, g_flash.data[at + i] & v);
    }
    return ESP_OK;
}
esp_err_t esp_partition_erase_range(const esp_partition_t *, size_t at, size_t n)
{
    std::lock_guard<std::recursive_mutex> l(g_flash.m);
    if (bad(at, n) || at % 4096 || n % 4096) return ESP_FAIL;
    if (g_flash.fail_erase) { g_flash.fail_erase--; return ESP_FAIL; }
    for (size_t s = at / 4096; s < (at + n) / 4096; s++) g_flash.erases[s]++;
    for (size_t i = 0; i < n; i++) g_flash.put(at + i, 0xFF);
    return ESP_OK;
}
