-- Fire Alarm IoT v2.0 — Minimal Aiven PostgreSQL Schema (S3-2a / §6.3)
-- Run in Aiven Web Query Editor. Drops legacy 4-table draft cleanly.

DROP TABLE IF EXISTS telemetry, alarm_events, devices, users, alarm_logs CASCADE;

CREATE TABLE users (
    id            SERIAL PRIMARY KEY,
    username      VARCHAR(64) UNIQUE NOT NULL,
    password_hash TEXT NOT NULL
);

CREATE TABLE alarm_logs (
    id         SERIAL PRIMARY KEY,
    node_id    VARCHAR(32) NOT NULL,
    state      VARCHAR(16) NOT NULL,
    risk       REAL,
    temp       REAL,
    hum        REAL,
    eco2 INT, tvoc INT,
    flame_mv REAL,
    mq2_mv     REAL,
    created_at TIMESTAMPTZ NOT NULL DEFAULT NOW()
);

CREATE INDEX idx_alarm_logs_created ON alarm_logs (created_at DESC);
