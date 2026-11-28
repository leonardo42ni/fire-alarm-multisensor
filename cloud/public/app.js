'use strict';

const SVG_NS = 'http://www.w3.org/2000/svg';

const GAUGE_SPECS = [
  { key: 'risk', label: 'Chỉ số Risk', unit: '/ 100', min: 0, max: 100, dec: 1, featured: true },
  { key: 'temp', label: 'Nhiệt độ (SHT31)', unit: '°C', min: 0, max: 80, dec: 1 },
  { key: 'hum', label: 'Độ ẩm (SHT31)', unit: '%RH', min: 0, max: 100, dec: 1 },
  { key: 'eco2', label: 'Khí eCO₂ (CCS811)', unit: 'ppm', min: 400, max: 2000, dec: 0 },
  { key: 'tvoc', label: 'Khí TVOC (CCS811)', unit: 'ppb', min: 0, max: 1000, dec: 0 },
  { key: 'mq2_mv', label: 'Khói MQ-2', unit: 'mV', min: 0, max: 4000, dec: 0 },
  { key: 'flame_mv', label: 'Hồng ngoại Flame', unit: 'mV', min: 0, max: 4000, dec: 0 },
];

const STATE_COLORS = {
  NORMAL: '#1a7f37',
  CAUTION: '#9a6700',
  WARNING: '#bc4c00',
  FIRE: '#cf222e',
};

const el = (id) => document.getElementById(id);
const gaugeDom = {};
let ws = null;
let reconnectTimer = null;
let loggedIn = false;

function buildGauges() {
  const grid = el('gauges-grid');
  grid.textContent = '';
  for (const spec of GAUGE_SPECS) {
    const panel = document.createElement('div');
    panel.className = spec.featured ? 'gauge-panel featured' : 'gauge-panel';

    const title = document.createElement('div');
    title.className = 'gauge-title';
    title.textContent = `${spec.label} (${spec.unit})`;

    const svg = document.createElementNS(SVG_NS, 'svg');
    svg.setAttribute('viewBox', '0 0 120 72');
    svg.setAttribute('class', 'gauge-svg');

    const track = document.createElementNS(SVG_NS, 'path');
    track.setAttribute('d', 'M 14 62 A 46 46 0 0 1 106 62');
    track.setAttribute('pathLength', '100');
    track.setAttribute('class', 'gauge-track');

    const fill = document.createElementNS(SVG_NS, 'path');
    fill.setAttribute('d', 'M 14 62 A 46 46 0 0 1 106 62');
    fill.setAttribute('pathLength', '100');
    fill.setAttribute('stroke-dasharray', '0 100');
    fill.setAttribute('class', 'gauge-fill');

    svg.appendChild(track);
    svg.appendChild(fill);

    const valEl = document.createElement('div');
    valEl.className = 'gauge-val';
    valEl.textContent = '--';

    const range = document.createElement('div');
    range.className = 'gauge-range';
    const minSpan = document.createElement('span');
    minSpan.textContent = String(spec.min);
    const maxSpan = document.createElement('span');
    maxSpan.textContent = String(spec.max);
    range.appendChild(minSpan);
    range.appendChild(maxSpan);

    panel.appendChild(title);
    panel.appendChild(svg);
    panel.appendChild(valEl);
    panel.appendChild(range);
    grid.appendChild(panel);

    gaugeDom[spec.key] = { spec, fill, valEl };
  }
}

function setGaugeValue(key, rawVal, color) {
  const entry = gaugeDom[key];
  if (!entry) return;
  const { spec, fill, valEl } = entry;
  const num = Number(rawVal);
  if (rawVal === null || rawVal === undefined || !Number.isFinite(num)) {
    valEl.textContent = '--';
    fill.setAttribute('stroke-dasharray', '0 100');
    return;
  }
  const pct = Math.max(0, Math.min(100, ((num - spec.min) / (spec.max - spec.min)) * 100));
  fill.setAttribute('stroke-dasharray', `${pct.toFixed(1)} 100`);
  if (color) fill.style.stroke = color;
  valEl.textContent = num.toFixed(spec.dec);
}

function fmtNum(v, dec) {
  const n = Number(v);
  return (v === null || v === undefined || !Number.isFinite(n)) ? '--' : n.toFixed(dec);
}

function fmtTime(iso) {
  if (!iso) return '--';
  const d = new Date(iso);
  return Number.isNaN(d.getTime()) ? '--' : d.toLocaleTimeString('vi-VN', { hour12: false });
}

function fmtDateTime(iso) {
  if (!iso) return '--';
  const d = new Date(iso);
  return Number.isNaN(d.getTime()) ? '--' : d.toLocaleString('vi-VN', { hour12: false });
}

function setPill(node, ok, text) {
  node.textContent = text;
  node.className = ok ? 'pill ok' : 'pill bad';
}

function renderTelemetry(t) {
  if (!t) return;
  const state = typeof t.state === 'string' && t.state ? t.state : 'NORMAL';
  const riskColor = STATE_COLORS[state] || '#0969da';

  el('status-strip').className = `status-strip st-${state}`;
  el('state-text').textContent = state;
  el('node-text').textContent = `Node: ${t.node_id || '--'}`;
  el('seq-text').textContent = `Seq: ${t.seq ?? '--'}`;
  el('last-rx').textContent = `Cập nhật lúc: ${fmtTime(t.received_at)}`;

  for (const spec of GAUGE_SPECS) {
    setGaugeValue(spec.key, t[spec.key], spec.featured ? riskColor : undefined);
  }
}

function renderAlarmBanner(a) {
  if (!a) return;
  const st = a.state || 'WARNING';
  if (st === 'WARNING' || st === 'FIRE') {
    el('alert-text').textContent =
      `CẢNH BÁO ${st} — Node ${a.node_id || '--'} | Risk: ${fmtNum(a.risk, 1)} | Temp: ${fmtNum(a.temp, 1)} °C | lúc ${fmtTime(a.created_at)}`;
    el('alert-banner').classList.remove('hidden');
  }
}

function makeAlarmRow(a) {
  const tr = document.createElement('tr');
  const cols = [
    fmtDateTime(a.created_at),
    a.node_id || '--',
    null,
    fmtNum(a.risk, 1),
    fmtNum(a.temp, 2),
    fmtNum(a.hum, 1),
    fmtNum(a.eco2, 0),
    fmtNum(a.tvoc, 0),
    fmtNum(a.flame_mv, 0),
    fmtNum(a.mq2_mv, 0),
  ];
  cols.forEach((val, idx) => {
    const td = document.createElement('td');
    if (idx === 2) {
      const span = document.createElement('span');
      const st = a.state || 'WARNING';
      span.className = `tag tag-${st}`;
      span.textContent = st;
      td.appendChild(span);
    } else {
      td.textContent = String(val);
    }
    tr.appendChild(td);
  });
  return tr;
}

function renderAlarmTable(list) {
  const tbody = el('alarm-tbody');
  tbody.textContent = '';
  if (!Array.isArray(list) || list.length === 0) {
    const tr = document.createElement('tr');
    const td = document.createElement('td');
    td.colSpan = 10;
    td.textContent = 'Chưa có sự kiện báo cháy nào.';
    tr.appendChild(td);
    tbody.appendChild(tr);
    return;
  }
  for (const a of list) tbody.appendChild(makeAlarmRow(a));
}

function prependAlarmRow(a) {
  const tbody = el('alarm-tbody');
  if (tbody.firstElementChild && tbody.firstElementChild.firstElementChild?.colSpan === 10) {
    tbody.textContent = '';
  }
  tbody.insertBefore(makeAlarmRow(a), tbody.firstChild);
  while (tbody.children.length > 50) tbody.removeChild(tbody.lastChild);
}

async function fetchAlarms() {
  const res = await fetch('/api/alarms');
  if (res.status === 401) return showLogin();
  if (!res.ok) return;
  const body = await res.json();
  renderAlarmTable(body.alarms);
}

function connectWs() {
  if (!loggedIn || ws) return;
  const proto = location.protocol === 'https:' ? 'wss:' : 'ws:';
  ws = new WebSocket(`${proto}//${location.host}/ws`);

  ws.onopen = () => setPill(el('ws-pill'), true, 'WS: Đã kết nối');
  ws.onmessage = (ev) => {
    let msg;
    try { msg = JSON.parse(ev.data); } catch (_) { return; }
    if (msg.type === 'init') {
      setPill(el('mqtt-pill'), !!msg.mqtt, msg.mqtt ? 'MQTT: Online' : 'MQTT: Offline');
      if (msg.telemetry) renderTelemetry(msg.telemetry);
      if (msg.alarm) renderAlarmBanner(msg.alarm);
    } else if (msg.type === 'status') {
      setPill(el('mqtt-pill'), !!msg.mqtt, msg.mqtt ? 'MQTT: Online' : 'MQTT: Offline');
    } else if (msg.type === 'telemetry') {
      renderTelemetry(msg.data);
    } else if (msg.type === 'alarm' && msg.data) {
      renderAlarmBanner(msg.data);
      prependAlarmRow(msg.data);
    }
  };
  ws.onclose = () => {
    ws = null;
    setPill(el('ws-pill'), false, 'WS: Mất kết nối');
    if (loggedIn && !reconnectTimer) {
      reconnectTimer = setTimeout(() => {
        reconnectTimer = null;
        connectWs();
      }, 3000);
    }
  };
}

function showLogin() {
  loggedIn = false;
  if (reconnectTimer) { clearTimeout(reconnectTimer); reconnectTimer = null; }
  if (ws) { ws.close(); ws = null; }
  el('dash-view').classList.add('hidden');
  el('login-view').classList.remove('hidden');
}

function showDashboard(me) {
  loggedIn = true;
  el('login-view').classList.add('hidden');
  el('dash-view').classList.remove('hidden');
  el('gw-pill').textContent = `GW: ${me.gw_id || 'gw-01'}`;
  el('user-pill').textContent = me.username || '--';
  setPill(el('mqtt-pill'), !!me.mqtt, me.mqtt ? 'MQTT: Online' : 'MQTT: Offline');
  fetchAlarms();
  connectWs();
}

el('login-form').addEventListener('submit', async (ev) => {
  ev.preventDefault();
  el('login-err').textContent = '';
  const username = el('username').value.trim();
  const password = el('password').value;
  try {
    const res = await fetch('/api/login', {
      method: 'POST',
      headers: { 'Content-Type': 'application/json' },
      body: JSON.stringify({ username, password }),
    });
    const data = await res.json().catch(() => ({}));
    if (!res.ok) {
      el('login-err').textContent = data.error || 'Đăng nhập thất bại';
      return;
    }
    const meRes = await fetch('/api/me');
    if (meRes.ok) showDashboard(await meRes.json());
  } catch (_) {
    el('login-err').textContent = 'Không kết nối được server';
  }
});

el('logout-btn').addEventListener('click', async () => {
  await fetch('/api/logout', { method: 'POST' }).catch(() => {});
  el('password').value = '';
  showLogin();
});

el('mute-btn').addEventListener('click', async () => {
  const msg = el('mute-msg');
  msg.textContent = 'Đang gửi...';
  try {
    const res = await fetch('/api/mute', { method: 'POST' });
    const data = await res.json().catch(() => ({}));
    msg.textContent = res.ok ? 'Đã gửi lệnh Mute tới GW' : (data.error || 'Lỗi gửi lệnh');
  } catch (_) {
    msg.textContent = 'Lỗi kết nối server';
  }
});

el('refresh-btn').addEventListener('click', () => fetchAlarms());
el('alert-close').addEventListener('click', () => el('alert-banner').classList.add('hidden'));

(async function init() {
  buildGauges();
  try {
    const res = await fetch('/api/me');
    if (res.ok) return showDashboard(await res.json());
  } catch (_) {}
  showLogin();
})();
