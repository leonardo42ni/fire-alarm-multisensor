'use strict';

const crypto = require('crypto');
const fs = require('fs');
const http = require('http');
const path = require('path');

require('dotenv').config({ path: path.join(__dirname, '.env') });

const bcrypt = require('bcryptjs');
const express = require('express');
const mqtt = require('mqtt');
const { Pool } = require('pg');
const { WebSocketServer, WebSocket } = require('ws');

const PORT = Number(process.env.PORT) || 3000;
const GW_ID = process.env.GW_ID || 'gw-01';
const COOKIE_NAME = 'fa_sid';
const SESSION_TTL_MS = 7 * 24 * 60 * 60 * 1000;
const SESSION_SECRET = (process.env.SESSION_SECRET || '').trim() ||
  (() => {
    console.warn('[auth] SESSION_SECRET missing; using ephemeral random secret');
    return crypto.randomBytes(32).toString('hex');
  })();

function buildSslConfig() {
  if (process.env.DB_CA_CERT && process.env.DB_CA_CERT.trim()) {
    return { rejectUnauthorized: true, ca: process.env.DB_CA_CERT.replace(/\\n/g, '\n') };
  }
  if (process.env.DB_CA_CERT_PATH && process.env.DB_CA_CERT_PATH.trim()) {
    const caPath = path.resolve(__dirname, process.env.DB_CA_CERT_PATH);
    return { rejectUnauthorized: true, ca: fs.readFileSync(caPath, 'utf8') };
  }
  return { rejectUnauthorized: false };
}

function stripSslMode(rawUrl) {
  if (!rawUrl) return rawUrl;
  try {
    const u = new URL(rawUrl);
    u.searchParams.delete('sslmode');
    return u.toString();
  } catch (_) {
    return rawUrl;
  }
}

const pool = new Pool({
  connectionString: stripSslMode(process.env.DATABASE_URL),
  max: 5,
  idleTimeoutMillis: 30000,
  connectionTimeoutMillis: 10000,
  ssl: buildSslConfig(),
});

pool.on('error', (err) => {
  console.error('[db] unexpected pool error:', err.message);
});

function signSession(username) {
  const payload = Buffer.from(
    JSON.stringify({ u: username, exp: Date.now() + SESSION_TTL_MS })
  ).toString('base64url');
  const sig = crypto.createHmac('sha256', SESSION_SECRET).update(payload).digest('base64url');
  return `${payload}.${sig}`;
}

function parseCookies(header) {
  const out = {};
  if (!header) return out;
  for (const part of header.split(';')) {
    const idx = part.indexOf('=');
    if (idx <= 0) continue;
    const k = part.slice(0, idx).trim();
    const v = part.slice(idx + 1).trim();
    try { out[k] = decodeURIComponent(v); } catch (_) { out[k] = v; }
  }
  return out;
}

function verifySession(cookieHeader) {
  const token = parseCookies(cookieHeader)[COOKIE_NAME];
  if (!token) return null;
  const dot = token.indexOf('.');
  if (dot <= 0) return null;
  const payload = token.slice(0, dot);
  const sig = token.slice(dot + 1);
  const expected = crypto.createHmac('sha256', SESSION_SECRET).update(payload).digest('base64url');
  if (sig.length !== expected.length) return null;
  if (!crypto.timingSafeEqual(Buffer.from(sig), Buffer.from(expected))) return null;
  try {
    const data = JSON.parse(Buffer.from(payload, 'base64url').toString('utf8'));
    if (typeof data.u !== 'string' || typeof data.exp !== 'number' || data.exp <= Date.now()) {
      return null;
    }
    return data.u;
  } catch (_) {
    return null;
  }
}

function isHttpsReq(req) {
  return process.env.NODE_ENV === 'production' ||
    req.secure ||
    req.get('x-forwarded-proto') === 'https';
}

function cookieOpts(req, maxAge) {
  const opts = { httpOnly: true, sameSite: 'lax', path: '/', secure: isHttpsReq(req) };
  if (maxAge !== undefined) opts.maxAge = maxAge;
  return opts;
}

function requireAuth(req, res, next) {
  const user = verifySession(req.headers.cookie);
  if (!user) return res.status(401).json({ error: 'Unauthorized' });
  req.user = user;
  next();
}

function numOrNull(v) {
  const n = Number(v);
  return Number.isFinite(n) ? n : null;
}

function intOrNull(v) {
  const n = Number(v);
  return Number.isFinite(n) ? Math.round(n) : null;
}

let mqttConnected = false;
let lastTelemetry = null;
let lastAlarm = null;
let mqttClient = null;

const app = express();
app.set('trust proxy', 1);
app.use(express.json({ limit: '16kb' }));
app.use(express.static(path.join(__dirname, 'public')));

app.get('/health', (_req, res) => {
  res.json({ ok: true, mqtt: mqttConnected });
});

app.post('/api/login', async (req, res) => {
  const username = typeof req.body?.username === 'string' ? req.body.username.trim() : '';
  const password = typeof req.body?.password === 'string' ? req.body.password : '';
  if (!username || !password) {
    return res.status(400).json({ error: 'Thieu tai khoan hoac mat khau' });
  }
  try {
    const { rows } = await pool.query(
      'SELECT username, password_hash FROM users WHERE username = $1 LIMIT 1',
      [username]
    );
    if (rows.length === 0 || !(await bcrypt.compare(password, rows[0].password_hash))) {
      return res.status(401).json({ error: 'Sai tai khoan hoac mat khau' });
    }
    res.cookie(COOKIE_NAME, signSession(rows[0].username), cookieOpts(req, SESSION_TTL_MS));
    return res.json({ username: rows[0].username });
  } catch (err) {
    console.error('[auth] login error:', err.message);
    return res.status(500).json({ error: 'Loi co so du lieu' });
  }
});

app.post('/api/logout', (req, res) => {
  res.clearCookie(COOKIE_NAME, cookieOpts(req));
  res.json({ ok: true });
});

app.get('/api/me', requireAuth, (req, res) => {
  res.json({ username: req.user, gw_id: GW_ID, mqtt: mqttConnected });
});

app.get('/api/alarms', requireAuth, async (_req, res) => {
  try {
    const { rows } = await pool.query(
      'SELECT id, node_id, state, risk, temp, hum, eco2, tvoc, flame_mv, mq2_mv, created_at ' +
      'FROM alarm_logs ORDER BY created_at DESC LIMIT 50'
    );
    return res.json({ alarms: rows });
  } catch (err) {
    console.error('[db] /api/alarms error:', err.message);
    return res.status(500).json({ error: 'Khong doc duoc lich su bao chay' });
  }
});

app.post('/api/mute', requireAuth, (_req, res) => {
  if (!mqttClient || !mqttConnected) {
    return res.status(503).json({ error: 'MQTT broker chua ket noi' });
  }
  const topic = `gw/${GW_ID}/cmd`;
  mqttClient.publish(topic, JSON.stringify({ cmd: 'mute' }), { qos: 1 }, (err) => {
    if (err) {
      console.error('[mqtt] mute publish failed:', err.message);
      return res.status(500).json({ error: 'Gui lenh mute that bai' });
    }
    return res.json({ ok: true, topic });
  });
});

const server = http.createServer(app);
const wss = new WebSocketServer({ noServer: true });

function broadcast(msg) {
  const raw = JSON.stringify(msg);
  for (const client of wss.clients) {
    if (client.readyState === WebSocket.OPEN) {
      client.send(raw);
    }
  }
}

server.on('upgrade', (req, socket, head) => {
  let pathname = '';
  try { pathname = new URL(req.url, 'http://localhost').pathname; } catch (_) { pathname = ''; }
  if (pathname !== '/ws') {
    socket.destroy();
    return;
  }
  const user = verifySession(req.headers.cookie);
  if (!user) {
    socket.write('HTTP/1.1 401 Unauthorized\r\nConnection: close\r\n\r\n');
    socket.destroy();
    return;
  }
  wss.handleUpgrade(req, socket, head, (ws) => {
    ws.user = user;
    wss.emit('connection', ws, req);
  });
});

wss.on('connection', (ws) => {
  ws.send(JSON.stringify({
    type: 'init',
    mqtt: mqttConnected,
    telemetry: lastTelemetry,
    alarm: lastAlarm,
  }));
});

function startMqtt() {
  const host = (process.env.EMQX_HOST || '').trim();
  if (!host) {
    console.warn('[mqtt] EMQX_HOST not set; skipping MQTT connection');
    return;
  }
  const port = Number(process.env.EMQX_PORT) || 8883;
  const clientId = (process.env.EMQX_CLIENT_ID || '').trim() ||
    `fire-alarm-web-${crypto.randomBytes(3).toString('hex')}`;

  mqttClient = mqtt.connect(`mqtts://${host}:${port}`, {
    username: process.env.EMQX_USER,
    password: process.env.EMQX_PASS,
    clientId,
    clean: true,
    keepalive: 30,
    reconnectPeriod: 5000,
  });

  mqttClient.on('connect', () => {
    mqttConnected = true;
    console.log('[mqtt] connected to', host);
    mqttClient.subscribe('gw/+/telemetry', { qos: 0 });
    mqttClient.subscribe('gw/+/alarm', { qos: 1 });
    broadcast({ type: 'status', mqtt: true });
  });

  const onDisconnect = () => {
    if (mqttConnected) {
      mqttConnected = false;
      broadcast({ type: 'status', mqtt: false });
    }
  };
  mqttClient.on('close', onDisconnect);
  mqttClient.on('offline', onDisconnect);
  mqttClient.on('error', (err) => {
    console.error('[mqtt] error:', err.message);
  });

  mqttClient.on('message', async (topic, payloadBuf) => {
    let data;
    try {
      data = JSON.parse(payloadBuf.toString('utf8'));
    } catch (_) {
      return;
    }
    if (!data || typeof data !== 'object') return;

    const parts = topic.split('/');
    const gwId = parts[1] || GW_ID;

    if (topic.endsWith('/telemetry')) {
      lastTelemetry = {
        ...data,
        gw_id: data.gw_id || gwId,
        received_at: new Date().toISOString(),
      };
      broadcast({ type: 'telemetry', data: lastTelemetry });
    } else if (topic.endsWith('/alarm')) {
      const nodeId = typeof data.node_id === 'string' && data.node_id ? data.node_id : gwId;
      const state = typeof data.state === 'string' && data.state ? data.state : 'WARNING';
      const vals = [
        nodeId,
        state,
        numOrNull(data.risk),
        numOrNull(data.temp),
        numOrNull(data.hum),
        intOrNull(data.eco2),
        intOrNull(data.tvoc),
        numOrNull(data.flame_mv),
        numOrNull(data.mq2_mv),
      ];
      try {
        const { rows } = await pool.query(
          'INSERT INTO alarm_logs (node_id, state, risk, temp, hum, eco2, tvoc, flame_mv, mq2_mv) ' +
          'VALUES ($1,$2,$3,$4,$5,$6,$7,$8,$9) RETURNING *',
          vals
        );
        lastAlarm = rows[0];
        broadcast({ type: 'alarm', data: lastAlarm });
      } catch (err) {
        console.error('[db] insert alarm failed:', err.message);
        broadcast({
          type: 'alarm',
          data: {
            node_id: nodeId,
            state,
            risk: vals[2],
            temp: vals[3],
            hum: vals[4],
            eco2: vals[5],
            tvoc: vals[6],
            flame_mv: vals[7],
            mq2_mv: vals[8],
            created_at: new Date().toISOString(),
          },
        });
      }
    }
  });
}

server.listen(PORT, () => {
  console.log(`[server] listening on port ${PORT}`);
  startMqtt();
});

function shutdown() {
  if (mqttClient) mqttClient.end(true);
  wss.close();
  server.close(() => {
    pool.end().finally(() => process.exit(0));
  });
}

process.on('SIGINT', shutdown);
process.on('SIGTERM', shutdown);
