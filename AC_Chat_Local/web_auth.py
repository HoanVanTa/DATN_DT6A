"""Local Smart Room accounts and browser sessions."""
from collections import deque
from contextlib import closing
from dataclasses import dataclass
from datetime import datetime, timezone
import hashlib
import hmac
import re
import secrets
import sqlite3
import threading
import time


ROLES = ("viewer", "operator", "admin")
IDLE_SECONDS = 30 * 60
SESSION_SECONDS = 8 * 60 * 60
LOGIN_WINDOW = 5 * 60
LOGIN_LIMIT = 5
MAX_SESSIONS = 128


class AuthError(ValueError):
    def __init__(self, message, status=400):
        super().__init__(message)
        self.status = status


@dataclass
class Session:
    username: str
    role: str
    csrf: str
    expires: float
    last_seen: float

    def public(self):
        return {"username": self.username, "role": self.role}


class WebAuth:
    def __init__(self, path, clock=time.monotonic):
        path.parent.mkdir(parents=True, exist_ok=True)
        self.path = path
        self.clock = clock
        self.lock = threading.Lock()
        self.hash_slots = threading.BoundedSemaphore(2)
        self.sessions = {}
        self.attempts = {}
        self.registrations = {}
        self.dummy_salt = secrets.token_bytes(16)
        with closing(self.connect()) as db, db:
            db.executescript("""
                CREATE TABLE IF NOT EXISTS account (
                    username TEXT PRIMARY KEY, role TEXT NOT NULL,
                    salt BLOB NOT NULL, password_hash BLOB NOT NULL
                );
                CREATE TABLE IF NOT EXISTS web_audit (
                    id INTEGER PRIMARY KEY, time TEXT NOT NULL,
                    username TEXT NOT NULL, event TEXT NOT NULL, result TEXT NOT NULL
                );
            """)

    def connect(self):
        return sqlite3.connect(self.path, timeout=3)

    def has_accounts(self):
        with closing(self.connect()) as db:
            return db.execute("SELECT 1 FROM account LIMIT 1").fetchone() is not None

    def derive(self, password, salt):
        if not self.hash_slots.acquire(blocking=False):
            raise AuthError("Đang xử lý đăng nhập. Thử lại sau vài giây.", 429)
        try:
            return hashlib.scrypt(password.encode("utf-8"), salt=salt, n=2**17,
                                  r=8, p=1, maxmem=192 * 1024 * 1024, dklen=32)
        finally:
            self.hash_slots.release()

    def create(self, body, actor=None, *, address=None):
        registering = address is not None
        initial = actor is None and not registering
        if set(body) != ({"username", "password"} if initial or registering else {"username", "password", "role"}):
            raise AuthError("Thông tin tài khoản không hợp lệ.")
        username, password = body["username"], body["password"]
        role = "admin" if initial else "viewer" if registering else body["role"]
        if not isinstance(username, str) or not re.fullmatch(r"[A-Za-z0-9._-]{3,32}", username):
            raise AuthError("Tên đăng nhập cần 3–32 ký tự gồm chữ, số, dấu chấm, gạch ngang hoặc gạch dưới.")
        if not isinstance(password, str) or not 15 <= len(password) <= 128:
            raise AuthError("Mật khẩu cần từ 15 đến 128 ký tự.")
        if role not in ROLES:
            raise AuthError("Quyền tài khoản không hợp lệ.")
        username = username.lower()
        if registering:
            self.limit_attempts(self.registrations, address)
        salt = secrets.token_bytes(16)
        digest = self.derive(password, salt)
        args = (username, role, salt, digest)
        with closing(self.connect()) as db, db:
            if initial:
                inserted = db.execute(
                    "INSERT INTO account SELECT ?, ?, ?, ? WHERE NOT EXISTS (SELECT 1 FROM account)", args
                )
                if not inserted.rowcount:
                    raise AuthError("Đã có tài khoản quản trị. Hãy đăng nhập.", 409)
            else:
                try:
                    db.execute("INSERT INTO account VALUES (?, ?, ?, ?)", args)
                except sqlite3.IntegrityError:
                    raise AuthError("Tên đăng nhập đã được sử dụng.", 409) from None
        self.record(actor or username, "Khởi tạo quản trị" if initial else "Tạo tài khoản " + username, "Thành công")
        return username, role

    def promote(self, username, actor):
        if not isinstance(username, str) or not re.fullmatch(r"[A-Za-z0-9._-]{3,32}", username):
            raise AuthError("Nhập tên đăng nhập hợp lệ.")
        username = username.lower()
        with closing(self.connect()) as db, db:
            updated = db.execute("UPDATE account SET role = 'operator' WHERE username = ? AND role = 'viewer'", (username,))
            if not updated.rowcount:
                raise AuthError("Cần chọn một tài khoản hiện có quyền chỉ xem.", 409)
        self.record(actor, "Cấp quyền điều khiển cho " + username, "Thành công")

    def limit_attempts(self, attempts, address):
        now = self.clock()
        with self.lock:
            stale = [ip for ip, times in attempts.items() if times[-1] <= now - LOGIN_WINDOW]
            for ip in stale:
                del attempts[ip]
            if address not in attempts and len(attempts) >= 256:
                raise AuthError("Thao tác tạm thời bị giới hạn. Thử lại sau ít phút.", 429)
            times = attempts.setdefault(address, deque())
            while times and times[0] <= now - LOGIN_WINDOW:
                times.popleft()
            if len(times) >= LOGIN_LIMIT:
                raise AuthError("Quá nhiều lần thử. Thử lại sau ít phút.", 429)
            times.append(now)

    def login(self, body, address):
        username, password = body.get("username"), body.get("password")
        if not isinstance(username, str) or not isinstance(password, str) or len(username) > 32 or len(password) > 128:
            raise AuthError("Thông tin đăng nhập không hợp lệ.")
        username = username.lower()
        self.limit_attempts(self.attempts, address)
        with closing(self.connect()) as db:
            stored = db.execute("SELECT role, salt, password_hash FROM account WHERE username = ?", (username,)).fetchone()
        digest = self.derive(password, stored[1] if stored else self.dummy_salt)
        if not stored or not hmac.compare_digest(digest, stored[2]):
            self.record(username if stored else "", "Đăng nhập", "Từ chối")
            raise AuthError("Tên đăng nhập hoặc mật khẩu chưa đúng.", 401)
        with self.lock:
            self.attempts.pop(address, None)
        self.record(username, "Đăng nhập", "Thành công")
        return username, stored[0]

    def start(self, username, role):
        now = self.clock()
        token = secrets.token_urlsafe(32)
        session = Session(username, role, secrets.token_urlsafe(32), now + SESSION_SECONDS, now)
        with self.lock:
            expired = [key for key, value in self.sessions.items() if self.expired(value, now)]
            for key in expired:
                del self.sessions[key]
            if len(self.sessions) >= MAX_SESSIONS:
                oldest = min(self.sessions, key=lambda key: self.sessions[key].last_seen)
                del self.sessions[oldest]
            self.sessions[token] = session
        return token, session

    @staticmethod
    def expired(session, now):
        return now >= session.expires or now - session.last_seen >= IDLE_SECONDS

    def session(self, token):
        now = self.clock()
        with self.lock:
            value = self.sessions.get(token)
            if value is not None:
                if self.expired(value, now):
                    del self.sessions[token]
                    return None
                value.last_seen = now
            return value

    def end(self, token):
        with self.lock:
            self.sessions.pop(token, None)

    def record(self, username, event, result):
        try:
            with closing(self.connect()) as db, db:
                db.execute("INSERT INTO web_audit(time, username, event, result) VALUES (?, ?, ?, ?)",
                           (datetime.now(timezone.utc).isoformat(timespec="seconds"), username, event, result))
                db.execute("DELETE FROM web_audit WHERE id <= last_insert_rowid() - 2000")
        except sqlite3.Error:
            # An audit write failure must not report a completed device command as failed.
            return

    def audit(self):
        with closing(self.connect()) as db:
            db.row_factory = sqlite3.Row
            return [dict(row) for row in db.execute(
                "SELECT time, username, event, result FROM web_audit ORDER BY id DESC LIMIT 30"
            )]
