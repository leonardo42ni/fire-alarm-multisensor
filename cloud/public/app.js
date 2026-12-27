'use strict';

const MQ2_LOW = 950;
const MQ2_HIGH = 1300;
const FLAME_TH = 2800;

const $ = (id) => document.getElementById(id);
let ws = null;
let timer = null;
let loggedIn = false;

const num = (v) => (v === null || v === undefined || !Number.isFinite(Number(v))) ? null : Number(v);
const fmt = (v, d) => { const n = num(v); return n === null ? '--' : n.toFixed(d); };
const fmtTime = (iso) => (iso ? new Date(iso).toLocaleTimeString('vi-VN', { hour12: false }) : '--');
const fmtDT = (iso) => (iso ? new Date(iso).toLocaleString('vi-VN', { hour12: false }) : '--');
const setSt = (id, ok, txt) => { const el = $(id); el.textContent = txt; el.className = ok ? 'ok' : 'bad'; };

function renderTelemetry(t) {
  if (!t) return;
  const st = t.state || 'NORMAL';
  $('status-strip').className = `status-strip st-${st}`;
  $('state-text').textContent = st;
  $('risk-text').textContent = `Risk: ${fmt(t.risk, 1)} / 100`;
  $('v-temp').textContent = fmt(t.temp, 1);
  $('v-hum').textContent = fmt(t.hum, 1);
  $('v-eco2').textContent = fmt(t.eco2, 0);
  $('v-tvoc').textContent = fmt(t.tvoc, 0);

  const mq = num(t.mq2_mv);
  if (mq === null) {
    $('v-mq2').textContent = '--';
    $('v-mq2').className = 'val';
    $('s-mq2').textContent = '-- mV';
  } else {
    $('v-mq2').textContent = mq >= MQ2_HIGH ? 'Nhiều khói' : (mq >= MQ2_LOW ? 'Ít khói' : 'Không');
    $('v-mq2').className = mq >= MQ2_HIGH ? 'val bad' : (mq >= MQ2_LOW ? 'val warn' : 'val ok');
    $('s-mq2').textContent = `${mq.toFixed(0)} mV`;
  }

  const fl = num(t.flame_mv);
  if (fl === null) {
    $('v-flame').textContent = '--';
    $('v-flame').className = 'val';
    $('s-flame').textContent = '-- mV';
  } else {
    $('v-flame').textContent = fl < FLAME_TH ? 'Có' : 'Không';
    $('v-flame').className = fl < FLAME_TH ? 'val bad' : 'val ok';
    $('s-flame').textContent = `${fl.toFixed(0)} mV`;
  }
}

function showBanner(a) {
  if (!a || (a.state !== 'WARNING' && a.state !== 'FIRE')) return;
  $('alert-text').textContent = `CẢNH BÁO ${a.state} — Risk: ${fmt(a.risk, 1)} | Temp: ${fmt(a.temp, 1)} °C | ${fmtTime(a.created_at)}`;
  $('alert-banner').classList.remove('hidden');
}

function makeRow(a) {
  const tr = document.createElement('tr');
  const st = a.state || 'WARNING';
  const vals = [fmtDT(a.created_at), a.node_id || '--', null, fmt(a.risk, 1), fmt(a.temp, 2),
    fmt(a.hum, 1), fmt(a.eco2, 0), fmt(a.tvoc, 0), fmt(a.flame_mv, 0), fmt(a.mq2_mv, 0)];
  vals.forEach((v, i) => {
    const td = document.createElement('td');
    if (i === 2) {
      const s = document.createElement('span');
      s.className = `tag tag-${st}`;
      s.textContent = st;
      td.appendChild(s);
    } else {
      td.textContent = String(v);
    }
    tr.appendChild(td);
  });
  return tr;
}

function renderAlarms(list) {
  const tb = $('alarm-tbody');
  tb.textContent = '';
  if (!Array.isArray(list) || list.length === 0) {
    const tr = document.createElement('tr');
    const td = document.createElement('td');
    td.colSpan = 10;
    td.textContent = 'Chưa có sự kiện báo cháy.';
    tr.appendChild(td);
    tb.appendChild(tr);
    return;
  }
  list.forEach((a) => tb.appendChild(makeRow(a)));
}

function prependAlarm(a) {
  const tb = $('alarm-tbody');
  if (tb.firstElementChild?.firstElementChild?.colSpan === 10) tb.textContent = '';
  tb.insertBefore(makeRow(a), tb.firstChild);
  while (tb.children.length > 50) tb.removeChild(tb.lastChild);
}

async function fetchAlarms() {
  const res = await fetch('/api/alarms');
  if (res.status === 401) return showLogin();
  if (res.ok) renderAlarms((await res.json()).alarms);
}

function connectWs() {
  if (!loggedIn || ws) return;
  const proto = location.protocol === 'https:' ? 'wss:' : 'ws:';
  ws = new WebSocket(`${proto}//${location.host}/ws`);
  ws.onopen = () => setSt('ws-st', true, 'WS: Online');
  ws.onmessage = (ev) => {
    let m;
    try { m = JSON.parse(ev.data); } catch (_) { return; }
    if (m.type === 'init') {
      setSt('mqtt-st', !!m.mqtt, m.mqtt ? 'MQTT: Online' : 'MQTT: Offline');
      renderTelemetry(m.telemetry);
      showBanner(m.alarm);
    } else if (m.type === 'status') {
      setSt('mqtt-st', !!m.mqtt, m.mqtt ? 'MQTT: Online' : 'MQTT: Offline');
    } else if (m.type === 'telemetry') {
      renderTelemetry(m.data);
    } else if (m.type === 'alarm' && m.data) {
      showBanner(m.data);
      prependAlarm(m.data);
    }
  };
  ws.onclose = () => {
    ws = null;
    setSt('ws-st', false, 'WS: Offline');
    if (loggedIn && !timer) timer = setTimeout(() => { timer = null; connectWs(); }, 3000);
  };
}

function showLogin() {
  loggedIn = false;
  if (timer) { clearTimeout(timer); timer = null; }
  if (ws) { ws.close(); ws = null; }
  $('dash-view').classList.add('hidden');
  $('login-view').classList.remove('hidden');
}

function showDash(me) {
  loggedIn = true;
  $('login-view').classList.add('hidden');
  $('dash-view').classList.remove('hidden');
  setSt('mqtt-st', !!me.mqtt, me.mqtt ? 'MQTT: Online' : 'MQTT: Offline');
  fetchAlarms();
  connectWs();
}

$('login-form').addEventListener('submit', async (ev) => {
  ev.preventDefault();
  $('login-err').textContent = '';
  const res = await fetch('/api/login', {
    method: 'POST',
    headers: { 'Content-Type': 'application/json' },
    body: JSON.stringify({ username: $('username').value.trim(), password: $('password').value }),
  });
  if (!res.ok) {
    $('login-err').textContent = 'Sai tài khoản hoặc mật khẩu';
    return;
  }
  const me = await fetch('/api/me');
  if (me.ok) showDash(await me.json());
});

$('logout-btn').addEventListener('click', async () => {
  await fetch('/api/logout', { method: 'POST' });
  $('password').value = '';
  showLogin();
});

$('mute-btn').addEventListener('click', async () => {
  const res = await fetch('/api/mute', { method: 'POST' });
  $('mute-msg').textContent = res.ok ? 'Đã gửi Mute' : 'Lỗi';
});

$('refresh-btn').addEventListener('click', fetchAlarms);
$('alert-close').addEventListener('click', () => $('alert-banner').classList.add('hidden'));

(async () => {
  const res = await fetch('/api/me');
  if (res.ok) return showDash(await res.json());
  showLogin();
})();
