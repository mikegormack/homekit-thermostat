#include "ControlServer.h"

#include <cJSON.h>
#include <esp_log.h>
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

#include "Timezones.h"

static const char *TAG = "ControlServer";

extern const char TRENDS_HTML[];  // TrendPage.cpp

// ---------------------------------------------------------------------------
// HTML page
// ---------------------------------------------------------------------------

static const char *CONTROL_HTML = R"html(<!DOCTYPE html>
<html>
<head>
  <meta charset="utf-8">
  <meta name="viewport" content="width=device-width,initial-scale=1">
  <title>Thermostat Control</title>
  <style>
    body  { font-family: sans-serif; max-width: 600px; margin: 24px auto 40px; padding: 0 16px; }
    .nav  { margin: 0 0 8px; }
    a     { color: #2a5db0; }
    h1    { font-size: 1.4em; }
    h2    { font-size: 1.1em; border-bottom: 1px solid #ccc; padding-bottom: 4px; margin-top: 0; }
    .card { border: 1px solid #ddd; border-radius: 8px; padding: 16px; margin-bottom: 16px; }
    .row  { display: flex; align-items: center; gap: 12px; margin: 8px 0; flex-wrap: wrap; }
    .lbl  { min-width: 110px; font-weight: bold; }
    .on   { color: #c0501a; font-weight: bold; }
    .off  { color: #888; }
    .err  { color: #c00; font-weight: bold; }
    .temp { font-size: 1.8em; }
    .hum  { color: #2a6db0; font-size: 0.95em; }
    .note { margin: 0 0 8px; font-size: 0.9em; color: #555; }
    button { padding: 7px 14px; cursor: pointer; border-radius: 4px; border: 1px solid #aaa; }
    button.stop { background: #fee; border-color: #c66; }
    input[type=number] { width: 56px; padding: 4px; }
    input[type=time], select { padding: 4px; }
    .scroll { overflow-x: auto; }
    table  { border-collapse: collapse; width: 100%; }
    td, th { padding: 6px 10px 6px 0; text-align: left; }
    th     { font-weight: normal; color: #666; font-size: 0.9em; }
    td:first-child { white-space: nowrap; }
    #msg, #omsg, #tzmsg, #psmsg, #mdmsg, #frmsg, #fmmsg, #fsmsg { font-size: 0.9em; }
  </style>
</head>
<body>
  <p class="nav"><a href="/">&larr; Home</a></p>
  <h1>Thermostat Control</h1>

  <div class="card">
    <h2>Status</h2>
    <div class="row">
      <span id="name" class="lbl">Ambient</span>
      <span id="temp" class="temp">--</span>
    </div>
    <div class="row"><span id="aname" class="lbl">Floor</span><span id="alt">--</span></div>
    <div class="row"><span class="lbl">Air</span><span id="hum" class="hum">--</span></div>
    <div class="row"><span class="lbl">Set point</span><span id="sp">--</span><span id="mode" class="off"></span></div>
    <div class="row"><span class="lbl">Heat demand</span><span id="heat" class="off">--</span></div>
    <div class="row"><span class="lbl">Time</span><span id="time">--</span></div>
    <div class="row">
      <label class="lbl" for="md">Mode</label>
      <select id="md" onchange="saveMode()"></select>
      <span id="mdmsg"></span>
    </div>
    <div class="row">
      <label class="lbl" for="fr">Frost protection</label>
      <input type="checkbox" id="fr" onchange="saveFrost()">
      <span id="frmsg"></span>
    </div>
    <p class="note">Away keeps 7 &deg;C until another mode is selected. Off does not heat at all, unless frost
      protection is on: then it keeps 7 &deg;C. Selecting a mode ends a temporary set point.</p>
    <div class="row">
      <label class="lbl" for="psens">Primary sensor</label>
      <select id="psens" onchange="saveSensor()"></select>
      <span id="psmsg"></span>
    </div>
    <p class="note">The heating follows the primary sensor, and the display shows it large.</p>
  </div>

  <div class="card">
    <h2>Fan</h2>
    <div class="row"><span class="lbl">Fan</span><span id="fan" class="off">--</span></div>
    <div class="row">
      <label class="lbl" for="fm">Mode</label>
      <select id="fm" onchange="saveFanMode()"></select>
      <span id="fmmsg"></span>
    </div>
    <div class="row">
      <span class="lbl">Auto</span>
      when the humidity reaches <input type="number" id="flim" min="40" max="95" step="1"> %,
      run for <input type="number" id="fmin" min="1" max="240" step="1"> min
      <button onclick="saveFan()">Save</button>
      <span id="fsmsg"></span>
    </div>
    <p class="note">In Auto the fan runs for that time and then stops, also if it is still humid. It starts again
      once the humidity has fallen 5 % below the limit and risen to it again.</p>
  </div>

  <div class="card">
    <h2>Temporary Set Point</h2>
    <p class="note">Overrides the mode for a while, also if it is off, then goes back to it.</p>
    <div class="row">
      <input type="number" id="osp" min="5" max="35" step="0.5" value="21"> &deg;C for
      <input type="number" id="ohr" min="0.5" max="24" step="0.5" value="2"> hours
      <button onclick="setOverride()">Set</button>
      <button class="stop" id="oclr" onclick="clearOverride()" disabled>Cancel</button>
    </div>
    <div id="omsg"></div>
  </div>

  <div class="card">
    <h2>Schedule</h2>
    <p class="note">Outside these times the set point is 7 &deg;C (away, frost protection). A window may run past midnight.</p>
    <div class="scroll">
    <table>
      <thead><tr><th></th><th>Enabled</th><th>From</th><th>To</th><th>Set point (&deg;C)</th></tr></thead>
      <tbody id="sched"></tbody>
    </table>
    </div>
    <div class="row" style="margin-top:12px">
      <button onclick="saveSchedule()">Save Schedule</button>
      <span id="msg"></span>
    </div>
    <div class="row">
      <label for="tz">Timezone</label>
      <select id="tz" onchange="saveTz()"></select>
      <span id="tzmsg"></span>
    </div>
  </div>

  <script>
    const DAYS = ['Mon–Fri', 'Sat–Sun'], WINDOWS = 2;
    const SENSORS = ['Ambient', 'Floor'];
    const MODES = ['Schedule', 'Away', 'Off'];
    const FAN_MODES = ['Off', 'On', 'Auto'];
    let fanLoaded = false;
    function $(id) { return document.getElementById(id); }
    function pad(n) { return String(n).padStart(2,'0'); }

    function flash(id, text) {
      $(id).textContent = text;
      setTimeout(() => { if ($(id).textContent === text) $(id).textContent = ''; }, 4000);
    }

    function post(url, body) {
      const opt = { method: 'POST' };
      if (body) { opt.headers = { 'Content-Type': 'application/json' }; opt.body = JSON.stringify(body); }
      return fetch(url, opt).then(r => r.text().then(t => { if (!r.ok) throw new Error(t); return t; }));
    }

    function fmtRemaining(s) {
      const h = Math.floor(s / 3600), m = Math.ceil(s % 3600 / 60);
      return m === 60 ? (h + 1) + ' h 0 min' : (h ? h + ' h ' : '') + m + ' min';
    }

    function refreshStatus() {
      return fetch('/api/status').then(r => r.json()).then(d => {
        $('temp').textContent = d.temp !== null ? d.temp.toFixed(1) + ' °C' : 'no reading';
        $('temp').className   = d.temp !== null ? 'temp' : 'err';
        $('name').textContent  = SENSORS[d.primary];
        $('aname').textContent = SENSORS[1 - d.primary];
        $('alt').textContent   = d.alt !== null ? d.alt.toFixed(1) + ' °C' : 'no reading';
        $('alt').className     = d.alt !== null ? '' : 'off';
        if (document.activeElement !== $('psens')) $('psens').value = d.primary;
        $('hum').textContent  = d.hum !== null ? d.hum.toFixed(0) + '% RH  ' + d.press.toFixed(0) + ' hPa' : '--';
        if (document.activeElement !== $('md')) $('md').value = d.mode;
        $('fr').checked       = d.frost;
        $('sp').textContent   = d.off && !d.frost ? '--' : d.setpoint.toFixed(1) + ' °C';
        $('mode').textContent = (d.off ? (d.frost ? 'off, frost protection' : 'off') : d.away ? 'away' : 'home') +
          (d.override ? ', temporary (' + fmtRemaining(d.remaining) + ' remaining)' : '');
        $('heat').textContent = d.heating ? 'ON' : 'OFF';
        $('heat').className   = d.heating ? 'on' : 'off';
        $('time').textContent = d.time ? d.time + (d.rtc ? ' (from the real-time clock, waiting for NTP)' : '')
          : 'not set yet (waiting for NTP' + (d.mode ? ')' : ', frost protection only)');
        $('oclr').disabled    = !d.override;
        $('fan').textContent  = d.fan_on ? 'RUNNING' + (d.fan === 2 ? ' (' + fmtRemaining(d.fan_left) + ' remaining)' : '')
          : d.fan !== 2 ? 'OFF' : d.fan_armed ? 'waiting for ' + d.fan_limit + '% humidity'
          : 'waiting for the humidity to fall below ' + (d.fan_limit - 5) + '%';
        $('fan').className    = d.fan_on ? 'on' : 'off';
        if (document.activeElement !== $('fm')) $('fm').value = d.fan;
        if (!fanLoaded) { $('flim').value = d.fan_limit; $('fmin').value = d.fan_min; fanLoaded = true; }
      }).catch(() => {});
    }

    function buildSchedule() {
      let h = '';
      DAYS.forEach((name, d) => {
        for (let w = 0; w < WINDOWS; w++) {
          const id = 'd' + d + 'w' + w;
          h += '<tr><td>' + (w ? '' : '<b>' + name + '</b>') + '</td>' +
            '<td><input type="checkbox" id="' + id + 'en"></td>' +
            '<td><input type="time" id="' + id + 's"></td>' +
            '<td><input type="time" id="' + id + 'e"></td>' +
            '<td><input type="number" id="' + id + 'sp" min="5" max="35" step="0.5"></td></tr>';
        }
      });
      $('sched').innerHTML = h;
    }

    function loadSchedule() {
      return fetch('/api/schedule').then(r => r.json()).then(s => {
        s.days.forEach((day, d) => day.windows.forEach((w, i) => {
          const id = 'd' + d + 'w' + i;
          $(id + 'en').checked = w.enabled;
          $(id + 's').value    = pad(w.start_h) + ':' + pad(w.start_min);
          $(id + 'e').value    = pad(w.end_h) + ':' + pad(w.end_min);
          $(id + 'sp').value   = w.setpoint || 20;
        }));
      }).catch(() => flash('msg', 'Could not load the schedule'));
    }

    function saveSchedule() {
      const days = DAYS.map((_, d) => {
        const windows = [];
        for (let i = 0; i < WINDOWS; i++) {
          const id = 'd' + d + 'w' + i;
          const s = $(id + 's').value.split(':'), e = $(id + 'e').value.split(':');
          windows.push({ enabled: $(id + 'en').checked,
            start_h: parseInt(s[0]) || 0, start_min: parseInt(s[1]) || 0,
            end_h: parseInt(e[0]) || 0, end_min: parseInt(e[1]) || 0,
            setpoint: parseFloat($(id + 'sp').value) });
        }
        return { windows };
      });
      post('/api/schedule', { days }).then(t => { flash('msg', t); refreshStatus(); })
        .catch(e => flash('msg', e.message));
    }

    function setOverride() {
      post('/api/override', { setpoint: parseFloat($('osp').value), hours: parseFloat($('ohr').value) })
        .then(t => { flash('omsg', t); setTimeout(refreshStatus, 300); }).catch(e => flash('omsg', e.message));
    }

    function clearOverride() {
      post('/api/override/clear').then(t => { flash('omsg', t); setTimeout(refreshStatus, 300); })
        .catch(e => flash('omsg', e.message));
    }

    function loadTz() {
      return fetch('/api/timezone').then(r => r.json()).then(d => {
        $('tz').innerHTML = d.names.map((n, i) => '<option value="' + i + '">' + n + '</option>').join('');
        $('tz').value = d.index;
      }).catch(() => {});
    }

    function saveTz() {
      post('/api/timezone', { index: parseInt($('tz').value) })
        .then(t => { flash('tzmsg', t); refreshStatus(); }).catch(e => flash('tzmsg', e.message));
    }

    function saveSensor() {
      post('/api/sensor', { primary: parseInt($('psens').value) })
        .then(t => flash('psmsg', t)).catch(e => flash('psmsg', e.message))
        .then(() => { $('psens').blur(); setTimeout(refreshStatus, 300); });
    }

    function saveMode() {
      post('/api/mode', { mode: parseInt($('md').value) })
        .then(t => flash('mdmsg', t)).catch(e => flash('mdmsg', e.message))
        .then(() => { $('md').blur(); setTimeout(refreshStatus, 300); });
    }

    function saveFrost() {
      post('/api/frost', { on: $('fr').checked })
        .then(t => flash('frmsg', t)).catch(e => flash('frmsg', e.message))
        .then(() => setTimeout(refreshStatus, 300));
    }

    function saveFanMode() {
      post('/api/fan', { mode: parseInt($('fm').value) })
        .then(t => flash('fmmsg', t)).catch(e => flash('fmmsg', e.message))
        .then(() => { $('fm').blur(); setTimeout(refreshStatus, 300); });
    }

    function saveFan() {
      post('/api/fan', { limit: parseFloat($('flim').value), minutes: parseFloat($('fmin').value) })
        .then(t => flash('fsmsg', t)).catch(e => flash('fsmsg', e.message))
        .then(() => { fanLoaded = false; setTimeout(refreshStatus, 300); });
    }

    $('fm').innerHTML = FAN_MODES.map((n, i) => '<option value="' + i + '">' + n + '</option>').join('');
    $('md').innerHTML = MODES.map((n, i) => '<option value="' + i + '">' + n + '</option>').join('');
    $('psens').innerHTML = SENSORS.map((n, i) => '<option value="' + i + '">' + n + '</option>').join('');
    buildSchedule();
    // One request at a time: the device keeps only a few sockets open.
    loadSchedule().then(loadTz).then(refreshStatus).then(() => setInterval(refreshStatus, 2000));
  </script>
</body>
</html>)html";

// ---------------------------------------------------------------------------
// Event log page
// ---------------------------------------------------------------------------

static const char *EVENTS_HTML = R"html(<!DOCTYPE html>
<html>
<head>
  <meta charset="utf-8">
  <meta name="viewport" content="width=device-width,initial-scale=1">
  <title>Event Log</title>
  <style>
    body  { font-family: sans-serif; max-width: 600px; margin: 24px auto 40px; padding: 0 16px; }
    .nav  { margin: 0 0 8px; }
    a     { color: #2a5db0; }
    h1    { font-size: 1.4em; }
    .row  { display: flex; align-items: center; gap: 12px; margin: 8px 0; flex-wrap: wrap; }
    button { padding: 7px 14px; cursor: pointer; border-radius: 4px; border: 1px solid #aaa; }
    button.stop { background: #fee; border-color: #c66; }
    table  { border-collapse: collapse; width: 100%; }
    td     { padding: 6px 10px; text-align: left; border-bottom: 1px solid #f0f0f0; }
    td:first-child { white-space: nowrap; color: #666; font-size: 0.85em; padding-right: 12px; }
  </style>
</head>
<body>
  <p class="nav"><a href="/">&larr; Home</a></p>
  <h1>Event Log</h1>
  <div class="row">
    <button class="stop" onclick="clearLog()">Clear Log</button>
    <span id="log-msg"></span>
  </div>
  <table id="log-table">
    <tbody id="log-body">
      <tr><td colspan="2" style="color:#aaa">Loading...</td></tr>
    </tbody>
  </table>

  <script>
    function pad(n) { return String(n).padStart(2,'0'); }

    const SRC = { 0:'WEB', 1:'KNOB', 2:'SCHED', 3:'HOMEKIT', 255:'SYS' };
    const EVT = {
      1:'heat demand on', 2:'heat demand off', 3:'temporary set point', 4:'temporary set point cancelled',
      5:'temporary set point ended', 6:'home', 7:'away', 8:'schedule saved',
      9:'sensor fault, heating off', 10:'boot', 11:'crash', 12:'sensor ok',
      13:'timezone changed', 14:'primary sensor selected', 15:'mode', 16:'frost protection',
      17:'fan on', 18:'fan off', 19:'fan', 20:'fan settings'
    };
    const FAN_MODES = { 0:'off', 1:'on', 2:'auto' };
    const SENSORS = { 0:'ambient', 1:'floor' };
    const MODES = { 0:'schedule', 1:'away', 2:'off' };
    const RST = { 1:'power on', 2:'reset pin', 3:'software', 4:'panic', 5:'interrupt watchdog',
                  6:'task watchdog', 7:'watchdog', 8:'deep sleep', 9:'brownout', 10:'SDIO' };

    function fmtDate(ts) {
      const d = new Date(ts * 1000);
      const Y = d.getFullYear();
      const Mo = pad(d.getMonth() + 1);
      const D = pad(d.getDate());
      const H = pad(d.getHours());
      const Mi = pad(d.getMinutes());
      const S = pad(d.getSeconds());
      return Y + '-' + Mo + '-' + D + ' ' + H + ':' + Mi + ':' + S;
    }

    function fmtEvt(e) {
      const ts = e.ts > 1600000000 ? fmtDate(e.ts) : '--';   // before the first NTP sync
      const name = EVT[e.type] || ('type ' + e.type);
      let extra = '';
      if ((e.type >= 1 && e.type <= 3) || (e.type === 8 && e.val)) {
        const t = e.val > 32767 ? e.val - 65536 : e.val;
        if (t !== -32768) extra = ' (' + (t / 10).toFixed(1) + '°C)';   // no reading
      } else if (e.type === 9 || e.type === 12 || e.type === 14) {
        extra = ' (' + (SENSORS[e.val] || 'sensor ' + e.val) + ')';
      } else if (e.type === 15) {
        extra = ' ' + (MODES[e.val] || e.val);
      } else if (e.type === 16) {
        extra = e.val ? ' on' : ' off';
      } else if (e.type === 17 || e.type === 18) {
        if (e.val !== 32768) extra = ' (' + (e.val / 10).toFixed(0) + '% humidity)';
      } else if (e.type === 19) {
        extra = ' ' + (FAN_MODES[e.val] || e.val);
      } else if (e.type === 20) {
        extra = ' (' + (e.val >> 8) + '%, ' + (e.val & 255) + ' min)';
      } else if (e.type === 10 || e.type === 11) {
        extra = ' (' + (RST[e.val] || 'reason ' + e.val) + ')';
      }
      return { ts, desc: (SRC[e.src] || 'SRC' + e.src) + ': ' + name + extra };
    }

    function refreshLog() {
      return fetch('/api/log')
        .then(r => { if (!r.ok) throw new Error('HTTP ' + r.status); return r.json(); })
        .then(entries => {
          const tbody = document.getElementById('log-body');
          tbody.innerHTML = '';
          if (!entries.length) {
            tbody.innerHTML = '<tr><td colspan="2" style="color:#aaa">No events yet</td></tr>';
            return;
          }
          entries.forEach(e => {
            const f = fmtEvt(e);
            const tr = document.createElement('tr');
            tr.innerHTML = '<td>' + f.ts + '</td><td>' + f.desc + '</td>';
            tbody.appendChild(tr);
          });
        }).catch(e => {
          const tbody = document.getElementById('log-body');
          if (tbody) tbody.innerHTML = '<tr><td colspan="2" style="color:#c00">Error: ' + e.message + '</td></tr>';
        });
    }

    function clearLog() {
      if (!confirm('Clear the event log?')) return;
      fetch('/api/log/clear', { method: 'POST' }).then(() => {
        document.getElementById('log-msg').textContent = 'Log cleared';
        setTimeout(() => document.getElementById('log-msg').textContent = '', 3000);
        refreshLog();
      });
    }

    refreshLog();
    setInterval(refreshLog, 10000);
  </script>
</body>
</html>)html";

// ---------------------------------------------------------------------------
// Helpers
// ---------------------------------------------------------------------------

static ControlServer *server_from_req(httpd_req_t *req)
{
    return static_cast<ControlServer *>(req->user_ctx);
}

static esp_err_t send_json(httpd_req_t *req, const char *json)
{
    httpd_resp_set_type(req, "application/json");
    httpd_resp_set_hdr(req, "Cache-Control", "no-store");
    return httpd_resp_sendstr(req, json);
}

static esp_err_t bad_request(httpd_req_t *req, const char *msg)
{
    httpd_resp_send_err(req, HTTPD_400_BAD_REQUEST, msg);
    return ESP_FAIL;
}

// Reads the whole body (it may arrive in several segments) and parses it. Sends the error reply itself.
static cJSON *recv_json(httpd_req_t *req)
{
    char body[1024];
    if (req->content_len == 0 || req->content_len >= sizeof(body))
    {
        bad_request(req, "Body missing or too long");
        return nullptr;
    }
    size_t got = 0;
    while (got < req->content_len)
    {
        int n = httpd_req_recv(req, body + got, req->content_len - got);
        if (n <= 0)
        {
            bad_request(req, "Incomplete body");
            return nullptr;
        }
        got += n;
    }
    body[got]   = '\0';
    cJSON *root = cJSON_Parse(body);
    if (!root)
        bad_request(req, "Invalid JSON");
    return root;
}

static bool get_number(const cJSON *obj, const char *key, double min, double max, double *out)
{
    const cJSON *v = cJSON_GetObjectItem(obj, key);
    // The negated form also rejects NaN.
    if (!cJSON_IsNumber(v) || !(v->valuedouble >= min && v->valuedouble <= max))
        return false;
    *out = v->valuedouble;
    return true;
}

static bool get_int(const cJSON *obj, const char *key, int max, uint8_t *out)
{
    double v;
    if (!get_number(obj, key, 0, max, &v) || v != floor(v))
        return false;
    *out = (uint8_t)v;
    return true;
}

// ---------------------------------------------------------------------------
// Server lifecycle
// ---------------------------------------------------------------------------

void ControlServer::start(httpd_handle_t server)
{
    httpd_uri_t uris[] = {
        {"/control", HTTP_GET, index_handler, this},
        {"/events", HTTP_GET, events_handler, this},
        {"/api/status", HTTP_GET, status_handler, this},
        {"/api/override", HTTP_POST, override_handler, this},
        {"/api/override/clear", HTTP_POST, override_clear_handler, this},
        {"/api/schedule", HTTP_GET, sched_get_handler, this},
        {"/api/schedule", HTTP_POST, sched_post_handler, this},
        {"/api/timezone", HTTP_GET, tz_get_handler, this},
        {"/api/timezone", HTTP_POST, tz_post_handler, this},
        {"/api/sensor", HTTP_POST, sensor_post_handler, this},
        {"/api/mode", HTTP_POST, mode_post_handler, this},
        {"/api/frost", HTTP_POST, frost_post_handler, this},
        {"/api/fan", HTTP_POST, fan_post_handler, this},
        {"/api/log", HTTP_GET, log_handler, this},
        {"/api/log/clear", HTTP_POST, log_clear_handler, this},
        {"/trends", HTTP_GET, trends_handler, this},
        {"/api/trend", HTTP_GET, trend_get_handler, this},
        {"/api/trend/csv", HTTP_GET, trend_csv_handler, this},
        {"/api/trend/clear", HTTP_POST, trend_clear_handler, this},
    };
    for (auto &u : uris)
        httpd_register_uri_handler(server, &u);

    ESP_LOGI(TAG, "Control handlers registered");
}

// ---------------------------------------------------------------------------
// Handlers
// ---------------------------------------------------------------------------

esp_err_t ControlServer::index_handler(httpd_req_t *req)
{
    httpd_resp_set_type(req, "text/html");
    return httpd_resp_sendstr(req, CONTROL_HTML);
}

esp_err_t ControlServer::events_handler(httpd_req_t *req)
{
    httpd_resp_set_type(req, "text/html");
    return httpd_resp_sendstr(req, EVENTS_HTML);
}

esp_err_t ControlServer::status_handler(httpd_req_t *req)
{
    ThermostatControl::Status st = server_from_req(req)->status();

    // Sensor values and time are null when unavailable
    char temp[16] = "null", alt[16] = "null", air[48] = "\"hum\":null,\"press\":null";
    if (st.main().ok)
        snprintf(temp, sizeof(temp), "%.2f", st.main().temperature);
    if (st.other().ok)
        snprintf(alt, sizeof(alt), "%.2f", st.other().temperature);
    if (st.ambient().ok)
        snprintf(air, sizeof(air), "\"hum\":%.1f,\"press\":%.1f", st.humidity, st.pressure);

    char when[40] = "null";
    if (st.th.time_valid)
    {
        time_t    now = time(nullptr);
        struct tm t;
        localtime_r(&now, &t);
        strftime(when, sizeof(when), "\"%a %Y-%m-%d %H:%M\"", &t);
    }

    char buf[512];
    snprintf(buf, sizeof(buf),
             "{\"primary\":%d,\"temp\":%s,\"alt\":%s,%s,\"setpoint\":%.1f,\"heating\":%s,\"away\":%s,"
             "\"override\":%s,\"remaining\":%lu,\"mode\":%d,\"off\":%s,\"frost\":%s,\"time\":%s,\"rtc\":%s,"
             "\"fan\":%d,\"fan_on\":%s,\"fan_left\":%lu,\"fan_limit\":%d,\"fan_min\":%d,\"fan_armed\":%s}",
             (int)st.primary, temp, alt, air, st.th.setpoint, st.th.heating ? "true" : "false", st.th.away ? "true" : "false",
             st.th.override_active ? "true" : "false", (unsigned long)st.th.override_remaining_s,
             (int)st.th.mode, st.th.off ? "true" : "false", st.th.frost ? "true" : "false", when,
             server_from_req(req)->time_from_rtc() ? "true" : "false", (int)st.fan.mode, st.fan.running ? "true" : "false",
             (unsigned long)st.fan.remaining_s, st.fan.limit, st.fan.minutes, st.fan.armed ? "true" : "false");
    return send_json(req, buf);
}

esp_err_t ControlServer::override_handler(httpd_req_t *req)
{
    cJSON *root = recv_json(req);
    if (!root)
        return ESP_FAIL;

    double setpoint, hours;
    bool   ok = get_number(root, "setpoint", Thermostat::MIN_SETPOINT, Thermostat::MAX_SETPOINT, &setpoint) &&
              get_number(root, "hours", 0.1, 24, &hours);
    cJSON_Delete(root);
    if (!ok)
        return bad_request(req, "Set point must be 5-35 C and time 0.1-24 hours");

    server_from_req(req)->override_set((float)setpoint, (float)hours);
    return httpd_resp_sendstr(req, "Temporary set point active");
}

esp_err_t ControlServer::override_clear_handler(httpd_req_t *req)
{
    server_from_req(req)->override_clear();
    return httpd_resp_sendstr(req, "Temporary set point cancelled");
}

esp_err_t ControlServer::sched_get_handler(httpd_req_t *req)
{
    ControlServer *s = server_from_req(req);

    char buf[640];
    int  n = snprintf(buf, sizeof(buf), "{\"days\":[");
    for (int d = 0; d < NUM_DAYS; d++)
    {
        n += snprintf(buf + n, sizeof(buf) - n, "%s{\"windows\":[", d ? "," : "");
        for (int i = 0; i < NUM_WINDOWS; i++)
        {
            Window w = s->sched_get(d, i);
            n += snprintf(buf + n, sizeof(buf) - n,
                          "%s{\"enabled\":%s,\"start_h\":%u,\"start_min\":%u,\"end_h\":%u,\"end_min\":%u,"
                          "\"setpoint\":%.1f}",
                          i ? "," : "", w.enabled ? "true" : "false", w.start_h, w.start_min, w.end_h, w.end_min,
                          w.setpoint);
        }
        n += snprintf(buf + n, sizeof(buf) - n, "]}");
    }
    snprintf(buf + n, sizeof(buf) - n, "]}");
    return send_json(req, buf);
}

// All windows are checked before any is stored.
static bool parse_week(const cJSON *root, ControlServer::Week &week)
{
    const cJSON *days = cJSON_GetObjectItem(root, "days");
    if (!cJSON_IsArray(days) || cJSON_GetArraySize(days) != ControlServer::NUM_DAYS)
        return false;

    for (int d = 0; d < ControlServer::NUM_DAYS; d++)
    {
        const cJSON *windows = cJSON_GetObjectItem(cJSON_GetArrayItem(days, d), "windows");
        if (!cJSON_IsArray(windows) || cJSON_GetArraySize(windows) != ControlServer::NUM_WINDOWS)
            return false;
        for (int i = 0; i < ControlServer::NUM_WINDOWS; i++)
        {
            const cJSON           *o  = cJSON_GetArrayItem(windows, i);
            const cJSON           *en = cJSON_GetObjectItem(o, "enabled");
            ControlServer::Window &w  = week[d][i];
            double                 sp;
            if (!cJSON_IsBool(en) || !get_int(o, "start_h", 23, &w.start_h) ||
                !get_int(o, "start_min", 59, &w.start_min) || !get_int(o, "end_h", 23, &w.end_h) ||
                !get_int(o, "end_min", 59, &w.end_min) ||
                !get_number(o, "setpoint", Thermostat::MIN_SETPOINT, Thermostat::MAX_SETPOINT, &sp))
                return false;
            w.enabled  = cJSON_IsTrue(en);
            w.setpoint = (float)sp;
        }
    }
    return true;
}

esp_err_t ControlServer::sched_post_handler(httpd_req_t *req)
{
    cJSON *root = recv_json(req);
    if (!root)
        return ESP_FAIL;

    Week week = {};
    bool ok   = parse_week(root, week);
    cJSON_Delete(root);
    if (!ok)
        return bad_request(req, "Not saved: every window needs a time and a set point of 5-35 C");

    if (!server_from_req(req)->sched_set(week))
    {
        httpd_resp_send_err(req, HTTPD_500_INTERNAL_SERVER_ERROR, "Schedule active but could not be stored");
        return ESP_FAIL;
    }
    return httpd_resp_sendstr(req, "Schedule saved");
}

esp_err_t ControlServer::tz_get_handler(httpd_req_t *req)
{
    char buf[512];
    int  n = snprintf(buf, sizeof(buf), "{\"index\":%d,\"names\":[", server_from_req(req)->tz_get());
    for (int i = 0; i < timezone_count() && n < (int)sizeof(buf) - 40; i++)
        n += snprintf(buf + n, sizeof(buf) - n, "%s\"%s\"", i ? "," : "", timezone_name(i));
    snprintf(buf + n, sizeof(buf) - n, "]}");
    return send_json(req, buf);
}

esp_err_t ControlServer::tz_post_handler(httpd_req_t *req)
{
    cJSON *root = recv_json(req);
    if (!root)
        return ESP_FAIL;

    uint8_t idx;
    bool    ok = get_int(root, "index", timezone_count() - 1, &idx);
    cJSON_Delete(root);
    if (!ok)
        return bad_request(req, "Unknown timezone");

    server_from_req(req)->tz_set(idx);
    return httpd_resp_sendstr(req, "Timezone saved");
}

esp_err_t ControlServer::sensor_post_handler(httpd_req_t *req)
{
    cJSON *root = recv_json(req);
    if (!root)
        return ESP_FAIL;

    uint8_t idx;
    bool    ok = get_int(root, "primary", ThermostatControl::NUM_SENSORS - 1, &idx);
    cJSON_Delete(root);
    if (!ok)
        return bad_request(req, "Unknown sensor");

    if (!server_from_req(req)->sensor_set(idx))
    {
        httpd_resp_send_err(req, HTTPD_500_INTERNAL_SERVER_ERROR, "Sensor selected but could not be stored");
        return ESP_FAIL;
    }
    return httpd_resp_sendstr(req, "Primary sensor saved");
}

esp_err_t ControlServer::mode_post_handler(httpd_req_t *req)
{
    cJSON *root = recv_json(req);
    if (!root)
        return ESP_FAIL;

    uint8_t mode;
    bool    ok = get_int(root, "mode", Thermostat::NUM_MODES - 1, &mode);
    cJSON_Delete(root);
    if (!ok)
        return bad_request(req, "Unknown mode");

    if (!server_from_req(req)->mode_set((Thermostat::Mode)mode))
    {
        httpd_resp_send_err(req, HTTPD_500_INTERNAL_SERVER_ERROR, "Mode selected but could not be stored");
        return ESP_FAIL;
    }
    return httpd_resp_sendstr(req, "Mode saved");
}

esp_err_t ControlServer::frost_post_handler(httpd_req_t *req)
{
    cJSON *root = recv_json(req);
    if (!root)
        return ESP_FAIL;

    const cJSON *on    = cJSON_GetObjectItem(root, "on");
    bool         ok    = cJSON_IsBool(on);
    bool         value = cJSON_IsTrue(on);
    cJSON_Delete(root);
    if (!ok)
        return bad_request(req, "Frost protection must be on or off");

    if (!server_from_req(req)->frost_set(value))
    {
        httpd_resp_send_err(req, HTTPD_500_INTERNAL_SERVER_ERROR, "Frost protection set but could not be stored");
        return ESP_FAIL;
    }
    return httpd_resp_sendstr(req, "Saved");
}

// {"mode": 0-2} and / or {"limit": %, "minutes": min}
esp_err_t ControlServer::fan_post_handler(httpd_req_t *req)
{
    cJSON *root = recv_json(req);
    if (!root)
        return ESP_FAIL;

    uint8_t    mode = 0, limit = 0, minutes = 0;
    const bool has_mode = cJSON_HasObjectItem(root, "mode");
    const bool has_set  = cJSON_HasObjectItem(root, "limit") || cJSON_HasObjectItem(root, "minutes");
    bool       ok       = (has_mode || has_set) && (!has_mode || get_int(root, "mode", FanControl::NUM_MODES - 1, &mode));
    if (ok && has_set)
        ok = get_int(root, "limit", FanControl::MAX_LIMIT, &limit) &&
             get_int(root, "minutes", FanControl::MAX_MINUTES, &minutes) && FanControl::valid_settings(limit, minutes);
    cJSON_Delete(root);
    if (!ok)
        return bad_request(req, "Mode must be 0-2, the limit 40-95 % and the time 1-240 min");

    if (!server_from_req(req)->fan_set(has_mode ? mode : -1, limit, minutes))
    {
        httpd_resp_send_err(req, HTTPD_500_INTERNAL_SERVER_ERROR, "Fan set but could not be stored");
        return ESP_FAIL;
    }
    return httpd_resp_sendstr(req, "Saved");
}

esp_err_t ControlServer::log_handler(httpd_req_t *req)
{
    // At most 52 bytes per entry
    const int len = EventLog::MAX_ENTRIES * 52 + 16;
    char     *buf = (char *)malloc(len);
    if (!buf)
        return httpd_resp_send_500(req);

    int n = server_from_req(req)->log_get(buf, len);
    httpd_resp_set_type(req, "application/json");
    httpd_resp_set_hdr(req, "Cache-Control", "no-store");
    esp_err_t ret = httpd_resp_send(req, buf, n);
    free(buf);
    return ret;
}

esp_err_t ControlServer::log_clear_handler(httpd_req_t *req)
{
    server_from_req(req)->log_clear();
    return httpd_resp_sendstr(req, "OK");
}

esp_err_t ControlServer::trends_handler(httpd_req_t *req)
{
    httpd_resp_set_type(req, "text/html");
    return httpd_resp_sendstr(req, TRENDS_HTML);
}

// ?hours=24, 168 or 720. Sends the error reply itself.
static bool get_range(httpd_req_t *req, int *hours)
{
    char q[32], v[8];
    *hours = 24;
    if (httpd_req_get_url_query_str(req, q, sizeof(q)) == ESP_OK && httpd_query_key_value(q, "hours", v, sizeof(v)) == ESP_OK)
        *hours = atoi(v);
    if (TrendLog::valid_range(*hours))
        return true;
    bad_request(req, "Hours must be 24, 168 or 720");
    return false;
}

esp_err_t ControlServer::trend_get_handler(httpd_req_t *req)
{
    int hours;
    if (!get_range(req, &hours))
        return ESP_FAIL;

    size_t len;
    char  *buf = server_from_req(req)->trend_get(hours, &len);
    if (!buf)
        return httpd_resp_send_500(req);
    httpd_resp_set_type(req, "application/json");
    httpd_resp_set_hdr(req, "Cache-Control", "no-store");
    esp_err_t ret = httpd_resp_send(req, buf, (ssize_t)len);
    free(buf);
    return ret;
}

esp_err_t ControlServer::trend_csv_handler(httpd_req_t *req)
{
    int hours;
    if (!get_range(req, &hours))
        return ESP_FAIL;

    // "thermostat-trends-2026-12-02-7d.csv". The header is sent with the first piece, so it has to stay here until then.
    time_t    now = time(nullptr);
    struct tm t;
    localtime_r(&now, &t);
    char date[16], name[80];
    strftime(date, sizeof(date), "%Y-%m-%d", &t);
    snprintf(name, sizeof(name), "attachment; filename=\"thermostat-trends-%s-%dd.csv\"", date, hours / 24);

    bool started = false;
    bool ok      = server_from_req(req)->trend_csv(hours, [&](const char *text, size_t len) {
        if (!started)
        {
            httpd_resp_set_type(req, "text/csv");
            httpd_resp_set_hdr(req, "Cache-Control", "no-store");
            httpd_resp_set_hdr(req, "Content-Disposition", name);
            started = true;
        }
        return httpd_resp_send_chunk(req, text, (ssize_t)len) == ESP_OK;
    });
    if (!started)
        return httpd_resp_send_500(req);
    // Without the end, and with the connection closed, the browser knows that the file is not complete
    return ok ? httpd_resp_send_chunk(req, nullptr, 0) : ESP_FAIL;
}

esp_err_t ControlServer::trend_clear_handler(httpd_req_t *req)
{
    server_from_req(req)->trend_clear();
    return httpd_resp_sendstr(req, "OK");
}
