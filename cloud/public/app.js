'use strict';

// Node status bitmasks (firmware/common/shared_config.h)
const FLAG_SHT_FAIL = 2;
const FLAG_GAS_BAD = 4;
const FLAG_MQ2_WARM = 8;

// Scaled ADC fault bounds (ADC_FAULT_LOW=20 mV, HIGH=3050 mV, ADC_DIV_RATIO=2.0)
const ADC_MIN_MV = 40;
const ADC_MAX_MV = 6100;

// Display thresholds derived from 18 real CSV runs in data/raw/
const MQ2_LOW_MV = 950;
const MQ2_HIGH_MV = 1300;
const FLAME_DETECT_MV = 2800;

const METRIC_SPECS = [
  { key: 'temp', label: 'Nhiệt độ · SHT31', unit: '°C', dec: 1, kind: 'num' },
  { key: 'hum', label: 'Độ ẩm · SHT31', unit: '%RH', dec: 1, kind: 'num' },
  { key: 'eco2', label: 'Khí eCO₂ · CCS811', unit: 'ppm', dec: 0, kind: 'num' },
  { key: 'tvoc', label: 'Khí TVOC · CCS811', unit: 'ppb', dec: 0, kind: 'num' },
  { key: 'mq2_mv', label: 'Khói · MQ-2', unit: '', kind: 'smoke' },
  { key: 'flame_mv', label: 'Hồng ngoại · KY-026', unit: '', kind: 'flame' },
];

const STATE_COLORS = {
  NORMAL: '#1a7f37',
  CAUTION: '#9a6700',
  WARNING: '#bc4c00',
  FIRE: '#cf222e',
};

const el = (id) => document.getElementById(id);
const metricDom = {};
let ws = null;
let reconnectTimer = null;
let loggedIn = false;

function buildMetrics() {
  const grid = el('metrics-grid');
  grid.textContent = '';
  for (const spec of METRIC_SPECS) {
    const box = document.createElement('div');
    box.className = 'metric-box';

    const label = document.createElement('div');
    label.className = 'metric-label';
    label.textContent = spec.label;

    const main = document.createElement('div');
    main.className = 'metric-main';

    const valEl = document.createElement('span');
    valEl.className = 'metric-val';
    valEl.textContent = '--';
    main.appendChild(valEl);

    if (spec.unit) {
      const unitEl = document.createElement('span');
      unitEl.className = 'metric-unit';
      unitEl.textContent = spec.unit;
      main.appendChild(unitEl);
    }

    const subEl = document.createElement('div');
    subEl.className = 'metric-sub';
    subEl.textContent = spec.kind === 'num' ? '' : '-- mV';

    box.appendChild(label);
    box.appendChild(main);
    box.appendChild(subEl);
    grid.appendChild(box);

    metricDom[spec.key] = { spec, valEl, subEl };
  }
}

function classifySmoke(rawVal, flags) {
  const num = Number(rawVal);
  if (rawVal === null || rawVal === undefined || !Number.isFinite(num)) {
    return { text: '--', cls: '', sub: '-- mV' };
  }
  if (num < ADC_MIN_MV || num >= ADC_MAX_MV) {
    return { text: 'Lỗi', cls: 'val-danger', sub: `${num.toFixed(0)} mV · lỗi cảm biến` };
  }
  let text = 'Không';
  let cls = 'val-ok';
  if (num >= MQ2_HIGH_MV) {
    text = 'Nhiều khói';
    cls = 'val-danger';
  } else if (num >= MQ2_LOW_MV) {
    text = 'Ít khói';
    cls = 'val-warn';
  }
  const sub = (flags & FLAG_MQ2_WARM) ? `${num.toFixed(0)} mV · đang ổn định` : `${num.toFixed(0)} mV`;
  return { text, cls, sub };
}

function classifyFlame(rawVal) {
  const num = Number(rawVal);
  if (rawVal === null || rawVal === undefined || !Number.isFinite(num)) {
    return { text: '--', cls: '', sub: '-- mV' };
  }
  if (num < ADC_MIN_MV || num >= ADC_MAX_MV) {
    return { text: 'Lỗi', cls: 'val-danger', sub: `${num.toFixed(0)} mV · lỗi cảm biến` };
  }
  if (num < FLAME_DETECT_MV) {
    return { text: 'Có', cls: 'val-danger', sub: `${num.toFixed(0)} mV` };
  }
  return { text: 'Không', cls: 'val-ok', sub: `${num.toFixed(0)} mV` };
}

function setMetricValue(key, rawVal, flags) {
  const entry = metricDom[key];
  if (!entry) return;
  const { spec, valEl, subEl } = entry;

  if (spec.kind === 'smoke') {
    const res = classifySmoke(rawVal, flags);
    valEl.textContent = res.text;
    valEl.className = res.cls ? `metric-val ${res.cls}` : 'metric-val';
    subEl.textContent = res.sub;
    return;
  }

  if (spec.kind === 'flame') {
    const res = classifyFlame(rawVal);
    valEl.textContent = res.text;
    valEl.className = res.cls ? `metric-val ${res.cls}` : 'metric-val';
    subEl.textContent = res.sub;
    return;
  }

  valEl.textContent = fmtNum(rawVal, spec.dec);
  valEl.className = 'metric-val';
  if ((key === 'temp' || key === 'hum') && (flags & FLAG_SHT_FAIL)) {
    subEl.textContent = 'Lỗi cảm biến (SHT31)';
  } else if ((key === 'eco2' || key === 'tvoc') && (flags & FLAG_GAS_BAD)) {
    subEl.textContent = 'Đang ổn định cảm biến';
  } else {
    subEl.textContent = '';
  }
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

function setConnStatus(node, ok, text) {
  node.textContent = text;
  node.className = ok ? 'meta-status status-ok' : 'meta-status status-bad';
}

function renderTelemetry(t) {
  if (!t) return;
  const state = typeof t.state === 'string' && t.state ? t.state : 'NORMAL';
  const riskColor = STATE_COLORS[state] || '#1f2328';
  const flags = Number.isFinite(Number(t.flags)) ? Number(t.flags) : 0;

  el('status-strip').className = `status-strip st-${state}`;
  el('state-text').textContent = state;
  el('risk-text').textContent = `Risk: ${fmtNum(t.risk, 1)} / 100`;
  el('risk-text').style.color = riskColor;
  el('node-text').textContent = `Node: ${t.node_id || '--'}`;
  el('seq-text').textContent = `Seq: ${t.seq ?? '--'}`;
  el('last-rx').textContent = `Cập nhật: ${fmtTime(t.received_at)}`;

  for (const spec of METRIC_SPECS) {
    setMetricValue(spec.key, t[spec.key], flags);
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

  ws.onopen = () => setConnStatus(el('ws-pill'), true, 'WS: Đã kết nối');
  ws.onmessage = (ev) => {
    let msg;
    try { msg = JSON.parse(ev.data); } catch (_) { return; }
    if (msg.type === 'init') {
      setConnStatus(el('mqtt-pill'), !!msg.mqtt, msg.mqtt ? 'MQTT: Online' : 'MQTT: Offline');
      if (msg.telemetry) renderTelemetry(msg.telemetry);
      if (msg.alarm) renderAlarmBanner(msg.alarm);
    } else if (msg.type === 'status') {
      setConnStatus(el('mqtt-pill'), !!msg.mqtt, msg.mqtt ? 'MQTT: Online' : 'MQTT: Offline');
    } else if (msg.type === 'telemetry') {
      renderTelemetry(msg.data);
    } else if (msg.type === 'alarm' && msg.data) {
      renderAlarmBanner(msg.data);
      prependAlarmRow(msg.data);
    }
  };
  ws.onclose = () => {
    ws = null;
    setConnStatus(el('ws-pill'), false, 'WS: Mất kết nối');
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
  setConnStatus(el('mqtt-pill'), !!me.mqtt, me.mqtt ? 'MQTT: Online' : 'MQTT: Offline');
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
  buildMetrics();
  try {
    const res = await fetch('/api/me');
    if (res.ok) return showDashboard(await res.json());
  } catch (_) {}
  showLogin();
})();
