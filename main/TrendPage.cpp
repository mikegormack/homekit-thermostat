// The /trends page. Served by ControlServer, the data comes from TrendLog.

extern const char TRENDS_HTML[];
const char        TRENDS_HTML[] = R"html(<!DOCTYPE html>
<html>
<head>
  <meta charset="utf-8">
  <meta name="viewport" content="width=device-width,initial-scale=1">
  <title>Trends</title>
  <style>
    :root { --ambient: #2a78d6; --floor: #eb6834; --humidity: #1baf7a; --heating: #e34948; }
    body  { font-family: sans-serif; max-width: 900px; margin: 24px auto 40px; padding: 0 16px; color: #222; }
    .nav  { margin: 0 0 8px; }
    a     { color: #2a5db0; }
    h1    { font-size: 1.4em; }
    h2    { font-size: 1.1em; border-bottom: 1px solid #ccc; padding-bottom: 4px; margin: 0 0 8px; }
    .card { border: 1px solid #ddd; border-radius: 8px; padding: 16px; margin-bottom: 16px; }
    .row  { display: flex; align-items: center; gap: 8px; margin: 8px 0 16px; flex-wrap: wrap; }
    .note { margin: 0 0 8px; font-size: 0.9em; color: #555; }
    button { padding: 7px 14px; cursor: pointer; border-radius: 4px; border: 1px solid #aaa; background: #f5f5f5; color: #222; }
    a.button { padding: 7px 14px; border-radius: 4px; border: 1px solid #aaa; background: #f5f5f5; color: #222;
               text-decoration: none; font-size: 13.33px; }
    button.stop { background: #fee; border-color: #c66; }
    button[aria-pressed=true] { background: #2a5db0; border-color: #2a5db0; color: #fff; }
    .legend { display: flex; gap: 16px; flex-wrap: wrap; font-size: 0.9em; color: #555; margin-bottom: 4px; }
    .legend b { color: #222; }
    .key  { display: inline-block; width: 16px; height: 2px; vertical-align: middle; margin-right: 6px; }
    .key.area { height: 10px; border-radius: 2px; }
    svg   { display: block; width: 100%; height: auto; touch-action: pan-y; }
    svg text { font: 11px sans-serif; fill: #666; }
    #charts { position: relative; transition: opacity .15s; outline-offset: 4px; }
    #charts.busy { opacity: .5; }
    #tip  { position: absolute; pointer-events: none; display: none; background: #fff; border: 1px solid #ccc;
            border-radius: 6px; padding: 8px 10px; font-size: 0.85em; color: #555; box-shadow: 0 2px 8px #0002; white-space: nowrap; }
    #tip div { margin-top: 3px; }
    #tip b { color: #222; }
    .scroll { overflow-x: auto; }
    table  { border-collapse: collapse; width: 100%; }
    td, th { padding: 6px 10px 6px 0; text-align: left; white-space: nowrap; border-bottom: 1px solid #f0f0f0; }
    th     { font-weight: normal; color: #666; font-size: 0.9em; }
    td:first-child { color: #666; font-size: 0.85em; }
  </style>
</head>
<body>
  <p class="nav"><a href="/">&larr; Home</a></p>
  <h1>Trends</h1>
  <div class="row" id="ranges"></div>
  <p class="note" id="note">Loading...</p>

  <div id="charts" tabindex="0" aria-label="Charts. Use the left and right arrow keys to read the values.">
    <div class="card"><h2>Temperature (&deg;C)</h2><div class="legend" id="l0"></div><svg id="c0"></svg></div>
    <div class="card"><h2>Humidity (%)</h2><div class="legend" id="l1"></div><svg id="c1"></svg></div>
    <div class="card"><h2>Heating active (% of the time)</h2><div class="legend" id="l2"></div><svg id="c2"></svg></div>
    <div id="tip"></div>
  </div>

  <div class="card">
    <h2>Latest values</h2>
    <div class="scroll">
    <table>
      <thead><tr><th>From</th><th>Ambient</th><th>Floor</th><th>Humidity</th><th>Heating active</th></tr></thead>
      <tbody id="rows"></tbody>
    </table>
    </div>
    <p class="note" style="margin-top:12px">The export has every 5-minute value of the last <span id="span"></span>, also where the charts show averages.</p>
    <div class="row" style="margin:12px 0 0">
      <a class="button" id="csv" download>Export CSV</a>
      <button class="stop" onclick="clearTrend()">Clear Trends</button>
      <span id="msg"></span>
    </div>
  </div>

  <script>
    const RANGES = [[24, '24 hours'], [168, '7 days'], [720, '30 days']];
    const PER = { 300: '5 minutes', 1800: '30 minutes', 7200: '2 hours' };
    const SERIES = [
      { name: 'Ambient', color: 'var(--ambient)', chart: 0, fmt: v => v.toFixed(1) + ' °C' },
      { name: 'Floor', color: 'var(--floor)', chart: 0, fmt: v => v.toFixed(1) + ' °C' },
      { name: 'Humidity', color: 'var(--humidity)', chart: 1, fmt: v => v + ' %' },
      { name: 'Heating active', color: 'var(--heating)', chart: 2, fmt: v => v + ' %', area: true },
    ];
    const ML = 40, MR = 12, MT = 8, MB = 24, HEIGHT = [220, 150, 130];
    let hours = 24, data = null, marker = null, latest = 0;

    function $(id) { return document.getElementById(id); }
    function pad(n) { return String(n).padStart(2,'0'); }
    function hm(d) { return pad(d.getHours()) + ':' + pad(d.getMinutes()); }
    function md(d) { return pad(d.getMonth() + 1) + '-' + pad(d.getDate()); }
    function when(i) {
      const d = new Date((data.start + i * data.step) * 1000);
      return d.getFullYear() + '-' + md(d) + ' ' + hm(d);
    }
    function value(i, s) { return data.rows[i] ? data.rows[i][s] : null; }
    function show(s, v) { return v === null ? '--' : SERIES[s].fmt(v); }
    function duration(s) {
      const m = Math.round(s / 60);
      return (m >= 60 ? Math.floor(m / 60) + ' h ' : '') + m % 60 + ' min';
    }

    function el(parent, name, attr, text) {
      const e = document.createElementNS('http://www.w3.org/2000/svg', name);
      for (const k in attr) e.setAttribute(k, attr[k]);
      if (text !== undefined) e.textContent = text;
      return parent.appendChild(e);
    }

    // Smallest and largest value of the scale, and the distance of its lines
    function scale(chart) {
      if (chart === 2) return [0, 100, 50];
      let lo = Infinity, hi = -Infinity;
      SERIES.forEach((s, k) => {
        if (s.chart === chart) data.rows.forEach((r, i) => {
          const v = value(i, k);
          if (v !== null) { lo = Math.min(lo, v); hi = Math.max(hi, v); }
        });
      });
      if (lo > hi) return chart ? [0, 100, 25] : [15, 25, 2];
      const span = Math.max(hi - lo, chart ? 20 : 2);
      const unit = [0.5, 1, 2, 5, 10, 20, 50].find(u => span / u <= 5) || 100;
      const a = Math.floor(lo / unit) * unit;
      let b = Math.ceil(hi / unit) * unit;
      while (b - a < 2 * unit) b += unit;
      return chart ? [Math.max(0, a), Math.min(100, b), unit] : [a, b, unit];
    }

    // Where a time is written below the chart: round hours, or midnight
    function ticks(width) {
      const out = [], end = data.start + data.rows.length * data.step, d = new Date(data.start * 1000);
      const room = Math.max(2, Math.floor(width / 60));
      if (hours === 24) {
        const every = [2, 3, 4, 6, 12].find(h => 24 / h <= room) || 24;
        d.setMinutes(0, 0, 0);
        for (; d / 1000 <= end; d.setHours(d.getHours() + 1))
          if (d / 1000 >= data.start && d.getHours() % every === 0) out.push([d / 1000, hm(d)]);
      } else {
        const every = [1, 2, 5, 10].find(n => hours / 24 / n <= room) || 15;
        d.setHours(0, 0, 0, 0);
        for (let n = 0; d / 1000 <= end; d.setDate(d.getDate() + 1))
          if (d / 1000 >= data.start && n++ % every === 0) out.push([d / 1000, md(d)]);
      }
      return out;
    }

    function drawChart(c) {
      const svg = $('c' + c), W = Math.max(260, svg.parentElement.clientWidth - 32), H = HEIGHT[c];
      const cw = W - ML - MR, ch = H - MT - MB, n = data.rows.length;
      svg.innerHTML = '';
      svg.setAttribute('viewBox', '0 0 ' + W + ' ' + H);
      const [lo, hi, unit] = scale(c);
      const X = i => ML + i / n * cw, Y = v => MT + ch * (1 - (v - lo) / (hi - lo));

      for (let v = lo; v <= hi + 1e-6; v += unit) {
        el(svg, 'line', { x1: ML, x2: ML + cw, y1: Y(v), y2: Y(v), stroke: v === lo ? '#bbb' : '#eee' });
        el(svg, 'text', { x: ML - 6, y: Y(v) + 4, 'text-anchor': 'end' }, String(Math.round(v * 10) / 10));
      }
      ticks(cw).forEach(([t, label]) => {
        const x = ML + (t - data.start) / (n * data.step) * cw;
        el(svg, 'line', { x1: x, x2: x, y1: MT + ch, y2: MT + ch + 4, stroke: '#bbb' });
        if (x > ML + 14 && x < ML + cw - 4) el(svg, 'text', { x: x, y: MT + ch + 18, 'text-anchor': 'middle' }, label);
      });

      $('l' + c).innerHTML = '';
      SERIES.forEach((s, k) => {
        if (s.chart !== c) return;
        let p = '', pen = false;
        for (let i = 0; i < n; i++) {
          const v = value(i, k);
          if (v === null) {
            if (pen && s.area) p += 'V' + Y(0) + 'Z';
            pen = false;
          } else if (s.area) {   // steps down to the base line
            p += (pen ? 'V' + Y(v) : 'M' + X(i) + ' ' + Y(0) + 'V' + Y(v)) + 'H' + X(i + 1);
            pen = true;
          } else {               // h0: one value on its own is a dot
            p += (pen ? 'L' : 'M') + X(i + 0.5).toFixed(1) + ' ' + Y(v).toFixed(1) + 'h0';
            pen = true;
          }
        }
        if (pen && s.area) p += 'V' + Y(0) + 'Z';
        if (p) el(svg, 'path', s.area ? { d: p, style: 'fill:' + s.color + ';fill-opacity:.75' }
          : { d: p, style: 'fill:none;stroke:' + s.color, 'stroke-width': 2, 'stroke-linejoin': 'round', 'stroke-linecap': 'round' });

        const item = document.createElement('span'), values = data.rows.map((r, i) => value(i, k)).filter(v => v !== null);
        item.innerHTML = '<span class="key' + (s.area ? ' area' : '') + '" style="background:' + s.color + '"></span>' + s.name + ' <b></b>';
        item.querySelector('b').textContent = !values.length ? 'no values'
          : s.area ? duration(data.heating) + ' in total'
          : show(k, Math.min(...values)) + ' to ' + show(k, Math.max(...values));
        $('l' + c).appendChild(item);
      });

      el(svg, 'line', { class: 'cross', y1: MT, y2: MT + ch, stroke: '#888', visibility: 'hidden' });
      const at = e => {
        const r = svg.getBoundingClientRect();
        mark(Math.floor(((e.clientX - r.left) * W / r.width - ML) / cw * n), svg);
      };
      svg.onpointermove = svg.onpointerdown = at;
      svg.onpointerleave = e => { if (e.pointerType === 'mouse') mark(null); };   // a tap stays
    }

    // The same time in all charts, with all its values
    function mark(i, near) {
      marker = i === null ? null : Math.max(0, Math.min(data.rows.length - 1, i));
      for (let c = 0; c < 3; c++) {
        const svg = $('c' + c), line = svg.querySelector('.cross'), box = svg.viewBox.baseVal;
        if (!line) continue;
        svg.querySelectorAll('.dot').forEach(d => d.remove());
        if (marker === null) { line.setAttribute('visibility', 'hidden'); continue; }
        const x = ML + (marker + 0.5) / data.rows.length * (box.width - ML - MR), [lo, hi] = scale(c);
        line.setAttribute('x1', x); line.setAttribute('x2', x); line.setAttribute('visibility', 'visible');
        SERIES.forEach((s, k) => {
          const v = value(marker, k);
          if (s.chart === c && v !== null)
            el(svg, 'circle', { class: 'dot', cx: x, cy: MT + (box.height - MT - MB) * (1 - (v - lo) / (hi - lo)), r: 4,
              style: 'fill:' + s.color, stroke: '#fff', 'stroke-width': 2 });
        });
      }
      const tip = $('tip');
      if (marker === null) { tip.style.display = 'none'; return; }
      tip.innerHTML = '<span></span>' + SERIES.map(s =>
        '<div><span class="key" style="background:' + s.color + '"></span><b></b> ' + s.name + '</div>').join('');
      tip.firstChild.textContent = when(marker);
      tip.querySelectorAll('b').forEach((b, k) => { b.textContent = show(k, value(marker, k)); });
      tip.style.display = 'block';
      const r = (near || $('c0')).getBoundingClientRect(), o = $('charts').getBoundingClientRect();
      const x = r.left - o.left + (ML + (marker + 0.5) / data.rows.length * (r.width - ML - MR));
      tip.style.left = (x + 14 + tip.offsetWidth > o.width ? x - 14 - tip.offsetWidth : x + 14) + 'px';
      tip.style.top  = (r.top - o.top + 8) + 'px';
    }

    function drawTable() {
      const body = $('rows');
      body.innerHTML = '';
      for (let i = data.rows.length - 1, n = 0; i >= 0 && n < 20; i--) {
        if (!data.rows[i]) continue;
        const tr = document.createElement('tr');
        [when(i)].concat(SERIES.map((s, k) => show(k, value(i, k)))).forEach(t => {
          tr.appendChild(document.createElement('td')).textContent = t;
        });
        body.appendChild(tr);
        n++;
      }
      if (!body.firstChild) body.innerHTML = '<tr><td colspan="5">Nothing recorded yet</td></tr>';
    }

    function draw() {
      $('note').textContent = !data.storage ? 'Trends are not recorded: the partition table on the device has no room for them. Flash it together with the firmware.'
        : !data.start ? 'The clock is not set yet (waiting for NTP). Recording starts after that.'
        : 'Averages over ' + PER[data.step] + '. A new value is recorded every 5 minutes.';
      $('charts').style.display = data.rows.length ? '' : 'none';
      if (data.rows.length) {
        for (let c = 0; c < 3; c++) drawChart(c);
        if (marker !== null) mark(marker);
      }
      drawTable();
    }

    function load() {
      const id = ++latest;
      return fetch('/api/trend?hours=' + hours).then(r => {
        if (!r.ok) throw new Error('HTTP ' + r.status);
        return r.json();
      }).then(d => {
        if (id !== latest) return;   // another range has been selected since
        data = d;
        draw();
      }).catch(e => {
        if (id === latest) $('note').textContent = 'Could not load the trends (' + e.message + ')';
      }).then(() => { if (id === latest) $('charts').classList.remove('busy'); });
    }

    function select(h) {
      hours = h;
      mark(null);
      document.querySelectorAll('#ranges button').forEach((b, i) => b.setAttribute('aria-pressed', RANGES[i][0] === h));
      $('csv').href = '/api/trend/csv?hours=' + h;
      $('span').textContent = RANGES.find(r => r[0] === h)[1];
      $('charts').classList.add('busy');
      load();
    }

    function clearTrend() {
      if (!confirm('Clear all recorded trends?')) return;
      fetch('/api/trend/clear', { method: 'POST' }).then(r => {
        $('msg').textContent = r.ok ? 'Trends cleared' : 'Could not be cleared';
        setTimeout(() => { $('msg').textContent = ''; }, 3000);
        return load();
      }).catch(() => { $('msg').textContent = 'Could not be cleared'; });
    }

    $('charts').addEventListener('keydown', e => {
      const by = { ArrowLeft: -1, ArrowRight: 1 }[e.key];
      if (e.key === 'Escape') mark(null);
      if (!by || !data || !data.rows.length) return;
      e.preventDefault();
      mark(marker === null ? data.rows.length - 1 : marker + by);
    });
    $('charts').addEventListener('blur', () => mark(null));
    document.addEventListener('pointerdown', e => { if (!e.target.closest('svg')) mark(null); });
    window.addEventListener('resize', () => { if (data) draw(); });

    RANGES.forEach(([h, name]) => {
      const b = document.createElement('button');
      b.textContent = name;
      b.onclick = () => select(h);
      $('ranges').appendChild(b);
    });
    select(24);
    setInterval(() => { if (!document.hidden) load(); }, 60000);
  </script>
</body>
</html>)html";
