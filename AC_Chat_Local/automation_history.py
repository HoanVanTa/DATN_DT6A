"""Durable local automation events and CSV export."""
from contextlib import closing
import csv
import io
import json
import sqlite3


class AutomationHistory:
    def __init__(self, path):
        self.path = path

    def append(self, event, *, once=False):
        self.path.parent.mkdir(parents=True, exist_ok=True)
        with closing(sqlite3.connect(self.path, timeout=1)) as db, db:
            db.execute("CREATE TABLE IF NOT EXISTS automation_events (payload TEXT NOT NULL)")
            if once:
                db.execute("CREATE TABLE IF NOT EXISTS observed_events (id TEXT PRIMARY KEY)")
                if not db.execute("INSERT OR IGNORE INTO observed_events VALUES (?)", (event['id'],)).rowcount:
                    return False
            db.execute("INSERT INTO automation_events (payload) VALUES (?)",
                       (json.dumps(event, ensure_ascii=False),))
            return True

    def recent(self, limit=30):
        if not self.path.is_file():
            return []
        with closing(sqlite3.connect(self.path, timeout=1)) as db:
            if not db.execute("SELECT 1 FROM sqlite_master WHERE name = 'automation_events'").fetchone():
                return []
            rows = db.execute("SELECT payload FROM automation_events ORDER BY rowid DESC LIMIT ?", (limit,))
            return [json.loads(payload) for payload, in rows]

    def export_csv(self):
        columns = {
            "time": "time", "session_id": "session", "event_id": "id", "event": "kind",
            "mode": "mode", "source": "source", "automation_enabled": "enabled", "room_count": "count",
            "room_count_at_poll": "observed_count",
            "entered": "entered", "exited": "exited", "quality": "quality", "room_issue": "room_issue",
            "previous_requested_c": "previous_temperature", "target_c": "temperature",
            "stable_for_seconds": "stable_for_seconds", "command": "command",
            "request_id": "request_id", "tx_sequence": "tx_sequence", "result": "result",
            "policy_json": "policy", "message": "message",
        }
        output = io.StringIO(newline="")
        writer = csv.writer(output)
        writer.writerow(columns)
        for event in reversed(self.recent(-1)):
            if "policy" in event:
                event["policy"] = json.dumps(event["policy"], ensure_ascii=False)
            writer.writerow(event.get(key) for key in columns.values())
        return output.getvalue().encode("utf-8-sig")
