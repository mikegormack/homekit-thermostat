#pragma once

#include <esp_http_server.h>
#include <functional>

// /system page: firmware and runtime status, restart.
class SystemServer
{
public:
    std::function<const char *()> rtc;  // state of the real-time clock

    void start(httpd_handle_t server);  // register handlers on a shared httpd

private:
    static esp_err_t index_handler(httpd_req_t *req);    // /system page
    static esp_err_t info_handler(httpd_req_t *req);     // /api/system
    static esp_err_t restart_handler(httpd_req_t *req);  // /api/system/restart
    static esp_err_t version_handler(httpd_req_t *req);
};
