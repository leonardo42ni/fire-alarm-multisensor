-- Fire Alarm IoT v2.0 — Demo User Seed (S3-2a / §6.3)
-- Default demo login: admin / admin123 (bcryptjs cost 10)
-- SECURITY: Rotate password before final demo or public deployment if desired.

INSERT INTO users (username, password_hash) VALUES
    ('admin', '$2a$10$Mh.G3GlgLQTnki7x.2Fmr.QYdybsitRC09dPy0Z9Dm7UNVa4pBbTy')
ON CONFLICT (username) DO NOTHING;
