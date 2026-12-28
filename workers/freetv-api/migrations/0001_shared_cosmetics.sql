CREATE TABLE IF NOT EXISTS shared_cosmetics (
    twitch_user_id TEXT PRIMARY KEY NOT NULL,
    paint_id TEXT,
    badge_id TEXT,
    updated_at TEXT NOT NULL DEFAULT (strftime('%Y-%m-%dT%H:%M:%fZ', 'now')),
    CHECK (paint_id IS NOT NULL OR badge_id IS NOT NULL)
);

CREATE INDEX IF NOT EXISTS shared_cosmetics_updated_at
    ON shared_cosmetics(updated_at);
