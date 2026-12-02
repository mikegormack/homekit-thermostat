
#include "SystemServer.h"
#include "WebLog.h"

#include <esp_log.h>
#include <stdio.h>
#include <esp_ota_ops.h>
#include <esp_timer.h>
#include <esp_app_format.h>
#include <esp_system.h>

static const char *TAG = "SystemServer";

static const char *SYSTEM_HTML = R"html(<!DOCTYPE html>
<html>
<head>
  <meta charset="utf-8">
  <meta name="viewport" content="width=device-width,initial-scale=1">
  <title>System</title>
  <style>
    body  { font-family: sans-serif; max-width: 600px; margin: 24px auto 40px; padding: 0 16px; }
    .nav  { margin: 0 0 8px; }
    a     { color: #2a5db0; }
    h1    { font-size: 1.4em; }
    h2    { font-size: 1.1em; border-bottom: 1px solid #ccc; padding-bottom: 4px; margin-top: 0; }
    .card { border: 1px solid #ddd; border-radius: 8px; padding: 16px; margin-bottom: 16px; }
    table { border-collapse: collapse; width: 100%; }
    td    { padding: 5px 8px 5px 0; }
    td:first-child { color: #666; width: 45%; }
    button { padding: 8px 16px; cursor: pointer; border-radius: 4px; border: 1px solid #aaa; }
    button.stop { background: #fee; border-color: #c66; }
    #rmsg { margin-top: 8px; font-weight: bold; }
  </style>
</head>
<body>
  <p class="nav"><a href="/">&larr; Home</a></p>
  <h1>System</h1>

  <div class="card">
    <h2>Status</h2>
    <table><tbody id="info"><tr><td>Loading...</td><td></td></tr></tbody></table>
  </div>

  <div class="card">
    <h2>Restart</h2>
    <p style="margin:0 0 12px;color:#555;font-size:0.9em">Heating turns off during the restart. A temporary set point is lost and the schedule applies.</p>
    <button class="stop" onclick="restart()">Restart thermostat</button>
    <div id="rmsg"></div>
  </div>

  <script>
    const RST = { 0:'unknown', 1:'power on', 2:'reset pin', 3:'software restart', 4:'crash (panic)',
                  5:'interrupt watchdog', 6:'task watchdog', 7:'watchdog', 8:'deep sleep', 9:'brownout', 10:'SDIO' };
    function dur(s) {
      const d = Math.floor(s / 86400), h = Math.floor(s % 86400 / 3600), m = Math.floor(s % 3600 / 60);
      return (d ? d + ' d ' : '') + (d || h ? h + ' h ' : '') + m + ' min';
    }
    function kb(b) { return (b / 1024).toFixed(0) + ' KB'; }
    function refresh() {
      fetch('/api/system').then(r => r.json()).then(d => {
        const rows = [
          ['Firmware', d.version],
          ['Built', d.date + ' ' + d.time],
          ['Running from', d.partition],
          ['ESP-IDF', d.idf],
          ['Uptime', dur(d.uptime_s)],
          ['Last restart', RST[d.reset_reason] || ('reason ' + d.reset_reason)],
          ['Real-time clock', d.rtc],
          ['Free memory (lowest)', kb(d.heap_free) + ' (' + kb(d.heap_min) + ')'],
        ];
        if (d.last_crash) rows.push(['Last crash', '<span style="color:#c00;word-break:break-all">' +
          d.last_crash.replace(/&/g, '&amp;').replace(/</g, '&lt;') + '</span>']);
        document.getElementById('info').innerHTML = rows.map(r => '<tr><td>' + r[0] + '</td><td>' + r[1] + '</td></tr>').join('');
      }).catch(() => {});
    }
    function restart() {
      if (!confirm('Restart the thermostat? A temporary set point is lost.')) return;
      fetch('/api/system/restart', { method: 'POST' }).then(r => r.text()).then(t => {
        document.getElementById('rmsg').textContent = t;
        setTimeout(() => location.reload(), 8000);
      });
    }
    refresh();
    setInterval(refresh, 5000);
  </script>
</body>
</html>)html";

// ---------------------------------------------------------------------------

void SystemServer::start(httpd_handle_t server)
{
    httpd_uri_t uris[] = {
        { "/system",             HTTP_GET,  index_handler,    nullptr },
        { "/api/system",         HTTP_GET,  info_handler,     this },
        { "/api/system/restart", HTTP_POST, restart_handler,  nullptr },
        { "/version",            HTTP_GET,  version_handler,  nullptr },
    };
    for (auto &u : uris)
        httpd_register_uri_handler(server, &u);

    ESP_LOGI(TAG, "System handlers registered");
}

// ---------------------------------------------------------------------------

esp_err_t SystemServer::version_handler(httpd_req_t *req)
{
    const esp_app_desc_t *desc = esp_app_get_description();
    httpd_resp_set_type(req, "text/plain");
    httpd_resp_sendstr(req, desc->version);
    return ESP_OK;
}

esp_err_t SystemServer::index_handler(httpd_req_t *req)
{
    httpd_resp_set_type(req, "text/html");
    httpd_resp_sendstr(req, SYSTEM_HTML);
    return ESP_OK;
}

esp_err_t SystemServer::info_handler(httpd_req_t *req)
{
    const esp_app_desc_t  *desc = esp_app_get_description();
    const esp_partition_t *part = esp_ota_get_running_partition();
    // Last crash text, JSON-escaped
    char        crash[600];
    size_t      k = 0;
    for (const char *p = weblog::last_crash(); *p && k < sizeof(crash) - 2; p++)
    {
        if (*p == '"' || *p == '\\')
            crash[k++] = '\\';
        crash[k++] = (*p >= ' ') ? *p : ' ';
    }
    crash[k] = '\0';

    char buf[1024];
    snprintf(buf, sizeof(buf),
             "{\"version\":\"%s\",\"date\":\"%s\",\"time\":\"%s\",\"idf\":\"%s\",\"partition\":\"%s\","
             "\"uptime_s\":%lld,\"reset_reason\":%d,\"rtc\":\"%s\",\"heap_free\":%lu,\"heap_min\":%lu,\"last_crash\":\"%s\"}",
             desc->version, desc->date, desc->time, desc->idf_ver, part ? part->label : "?",
             (long long)(esp_timer_get_time() / 1000000), (int)esp_reset_reason(),
             static_cast<SystemServer *>(req->user_ctx)->rtc(),
             (unsigned long)esp_get_free_heap_size(), (unsigned long)esp_get_minimum_free_heap_size(), crash);
    httpd_resp_set_type(req, "application/json");
    httpd_resp_set_hdr(req, "Cache-Control", "no-store");
    return httpd_resp_sendstr(req, buf);
}

esp_err_t SystemServer::restart_handler(httpd_req_t *req)
{
    ESP_LOGW(TAG, "Restart requested from the web page");
    httpd_resp_sendstr(req, "Restarting - this page reloads in a few seconds");

    // Restart after the reply has gone out.
    static esp_timer_handle_t t = nullptr;
    if (!t)
    {
        esp_timer_create_args_t args = {};
        args.callback                = [](void *) { esp_restart(); };
        args.name                    = "web_restart";
        esp_timer_create(&args, &t);
    }
    esp_timer_start_once(t, 1000000);
    return ESP_OK;
}
