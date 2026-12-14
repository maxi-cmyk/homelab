#pragma once
#include <pgmspace.h>

static const char DASHBOARD_HTML[] PROGMEM = R"rawliteral(<!doctype html>
<html lang="en">
<head>
<meta charset="utf-8">
<meta name="viewport" content="width=device-width,initial-scale=1">
<title>ESP32 Rogue-AP MitM Lab</title>
<style>
  :root { --bg:#0d1117; --card:#161b22; --border:#30363d; --text:#e6edf3; --muted:#8b949e; --ok:#3fb950; --bad:#f85149; --warn:#d29922; --accent:#58a6ff; }
  * { box-sizing:border-box; }
  body { margin:0; padding:24px; background:var(--bg); color:var(--text); font:14px/1.5 -apple-system,BlinkMacSystemFont,"Segoe UI",Roboto,sans-serif; max-width:960px; margin-inline:auto; }
  header { display:flex; flex-wrap:wrap; justify-content:space-between; align-items:center; gap:12px; margin-bottom:20px; }
  h1 { margin:0; font-size:20px; }
  .sub { color:var(--muted); font-size:13px; }
  button { background:#21262d; color:var(--text); border:1px solid var(--border); padding:8px 14px; border-radius:6px; cursor:pointer; font-weight:600; }
  button:hover { border-color:var(--accent); }
  .banner { padding:14px 16px; border-radius:8px; border:1px solid var(--border); margin-bottom:18px; font-weight:600; display:flex; justify-content:space-between; align-items:center; }
  .banner.idle { background:#161b22; color:var(--muted); }
  .banner.exposed { background:rgba(248,81,73,.14); border-color:var(--bad); color:#ff7b72; }
  .banner.protected { background:rgba(63,185,80,.14); border-color:var(--ok); color:#56d364; }
  .grid { display:grid; grid-template-columns:repeat(auto-fit,minmax(190px,1fr)); gap:12px; margin-bottom:18px; }
  .card { background:var(--card); border:1px solid var(--border); border-radius:8px; padding:14px; }
  .label { color:var(--muted); font-size:12px; text-transform:uppercase; letter-spacing:.04em; }
  .val { font-size:26px; font-weight:700; margin-top:4px; font-variant-numeric:tabular-nums; }
  .val.bad { color:var(--bad); }
  .val.ok { color:var(--ok); }
  .feed { background:var(--card); border:1px solid var(--border); border-radius:8px; padding:14px; }
  .feed h2 { margin:0 0 10px; font-size:14px; color:var(--muted); text-transform:uppercase; letter-spacing:.04em; }
  pre { margin:0; font:12px/1.6 ui-monospace,SFMono-Regular,Menlo,monospace; max-height:360px; overflow:auto; white-space:pre-wrap; word-break:break-word; }
  .ev-http { color:#ff7b72; }
  .ev-enc { color:#56d364; }
  .ev-sys { color:var(--accent); }
</style>
</head>
<body>
<header>
  <div>
    <h1>ESP32 Rogue-AP MitM Lab</h1>
    <div class="sub" id="meta">Polling ESP32 live tap...</div>
  </div>
  <button id="resetBtn" type="button">Reset Counters</button>
</header>

<div id="banner" class="banner idle">
  <span id="verdict">Waiting for client traffic on SoftAP...</span>
  <span id="uptime">--</span>
</div>

<div class="grid">
  <div class="card"><div class="label">Cleartext HTTP Hits</div><div class="val" id="httpHits">0</div></div>
  <div class="card"><div class="label">Opaque / Encrypted</div><div class="val" id="opaqueHits">0</div></div>
  <div class="card"><div class="label">TCP Forwarded</div><div class="val" id="tcpStats">0</div><div class="sub" id="tcpBytes">0 KB</div></div>
  <div class="card"><div class="label">UDP Forwarded</div><div class="val" id="udpStats">0</div><div class="sub" id="udpBytes">0 KB</div></div>
</div>

<div class="feed">
  <h2>Live Packet Tap (Recent Events — Auth Headers Redacted)</h2>
  <pre id="events">No packets captured yet.</pre>
</div>

<script>
const $ = id => document.getElementById(id);
const fmtKB = b => (b / 1024).toFixed(1) + ' KB';

function renderEvents(list) {
  const pre = $('events');
  pre.textContent = '';
  if (!list.length) { pre.textContent = 'No packets captured yet.'; return; }
  for (const line of list) {
    const span = document.createElement('div');
    if (line.startsWith('[CLEARTEXT')) span.className = 'ev-http';
    else if (line.startsWith('[ENCRYPTED') || line.startsWith('[OPAQUE')) span.className = 'ev-enc';
    else span.className = 'ev-sys';
    span.textContent = line;
    pre.appendChild(span);
  }
}

async function poll() {
  try {
    const r = await fetch('/api/status', { cache: 'no-store' });
    const d = await r.json();
    $('httpHits').textContent = d.http_hits;
    $('httpHits').className = 'val ' + (d.http_hits > 0 ? 'bad' : 'ok');
    $('opaqueHits').textContent = d.opaque_hits;
    $('tcpStats').textContent = d.tcp_pkts;
    $('tcpBytes').textContent = fmtKB(d.tcp_bytes);
    $('udpStats').textContent = d.udp_pkts;
    $('udpBytes').textContent = fmtKB(d.udp_bytes);
    $('uptime').textContent = 'up ' + d.uptime_s + 's';
    $('meta').textContent = 'SoftAP: ' + d.ap_ssid + ' (' + d.ap_ip + ') -> Upstream: ' + d.sta_ip + ' | Tap: ' + (d.tap_ok ? 'ACTIVE' : 'PENDING');

    const b = $('banner');
    if (d.http_hits > 0) {
      b.className = 'banner exposed';
      $('verdict').textContent = 'EXPOSED — Cleartext HTTP metadata observed by Rogue AP';
    } else if (d.opaque_hits > 0) {
      b.className = 'banner protected';
      $('verdict').textContent = 'PROTECTED — Encrypted / opaque traffic only (0 cleartext HTTP)';
    } else {
      b.className = 'banner idle';
      $('verdict').textContent = 'Waiting for client traffic on ' + d.ap_ssid + '...';
    }
    renderEvents(d.events);
  } catch (e) {
    $('meta').textContent = 'Connection lost — retrying...';
  }
}

$('resetBtn').addEventListener('click', async () => {
  await fetch('/api/reset', { method: 'POST' });
  poll();
});

poll();
setInterval(poll, 2000);
</script>
</body>
</html>)rawliteral";
