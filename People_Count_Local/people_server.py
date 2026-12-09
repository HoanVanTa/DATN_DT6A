"""Local, sensor-only edge experiment. No IR, chat or automatic device control."""
import os
os.environ.setdefault("OMP_NUM_THREADS", "1")
os.environ.setdefault("OPENBLAS_NUM_THREADS", "1")
import argparse
from collections import deque
import json
from pathlib import Path
import secrets
import threading
import time
from http.server import BaseHTTPRequestHandler, ThreadingHTTPServer

import serial
from serial.tools import list_ports
if __package__:
    from .edge import EdgeEngine, frame_arrays
    from .radar import RadarStream
else:
    from edge import EdgeEngine, frame_arrays
    from radar import RadarStream

ROOT = Path(__file__).resolve().parent
MAX_FRAME_AGE = 0.8


def sequence_is_newer(sequence, previous):
    return 0 < (sequence - previous) % 2**32 < 2**31


class PeopleApp:
    def __init__(self, lan_device=None):
        self.engine = EdgeEngine()
        self.engine.configure({"min_area": 6})
        self.radar = RadarStream()
        self.lock = threading.RLock()
        self.port = None
        self.handle = None
        self.connected = False
        self.generation = 0
        self.error = "Chưa kết nối board."
        self.sensor = {}
        self.received = 0
        self.connected_at = None
        self.last_frame_received = None
        self.lan_device = lan_device
        self.lan_target = None
        self.lan_boot = None
        self.lan_sequence = 0
        self.lan_received_at = None
        self.lan_reads = self.lan_errors = 0
        self.lan_round_trip_ms = None
        self.lan_edge = None
        self.lan_event_times = {}
        self.log = deque(maxlen=30)
        self.stop = threading.Event()
        self.thread = threading.Thread(target=self._reader, daemon=True)
        self.thread.start()

    def connect(self, port, *, require_present=True):
        if not isinstance(port, str) or not port or (
                require_present and port not in [p.device for p in list_ports.comports()]):
            raise ValueError("Cổng COM không có trên máy. Cắm board rồi làm mới danh sách.")
        with self.lock:
            if port == self.port and self.connected:
                return
            self._disconnect()
            self.engine = EdgeEngine()
            self.engine.configure({"min_area": 6})
            self.port = port
            self.sensor = {}
            self.received = 0
            self.last_frame_received = None
            self.error = "Đang mở cổng USB…"

    def _disconnect(self):
        self.generation += 1
        self.port = None
        self.connected = False
        if self.handle:
            self.handle.close()
        self.handle = None
        self.lan_target = self.lan_boot = self.lan_received_at = None
        self.lan_edge = None
        self.lan_event_times.clear()
        self.lan_sequence = 0
        self.lan_reads = self.lan_errors = 0
        self.lan_round_trip_ms = None
        self.engine.link_lost()
        self.radar.reset()

    def disconnect(self):
        with self.lock:
            if self.lan_device is not None and self.port is None:
                return
            self._disconnect()
            self.error = "Đã nhả cổng USB. Có thể nạp firmware trong Arduino IDE; nạp xong bấm Kết nối để đọc cảm biến lại."

    def close(self):
        self.stop.set()
        self.disconnect()
        self.thread.join(timeout=2)

    def _reader(self):
        while not self.stop.is_set():
            with self.lock:
                port = self.port
                generation = self.generation
            if not port:
                if self.lan_device is not None:
                    self._poll_lan(generation)
                self.stop.wait(0.15)
                continue
            connection = None
            try:
                with self.lock:
                    if port != self.port or generation != self.generation:
                        continue
                    # Serialize opening with disconnect: its API response must
                    # guarantee that an in-flight open cannot reclaim the port.
                    connection = serial.Serial(port, 115200, timeout=0.25, write_timeout=1)
                    self.handle, self.connected, self.error = connection, True, ""
                    self.connected_at = time.monotonic()
                buffer = bytearray()
                discard = False
                while not self.stop.is_set():
                    with self.lock:
                        if (self.port != port or generation != self.generation or
                                self.handle is not connection):
                            break
                    chunk = connection.read(min(max(connection.in_waiting, 1), 4096))
                    with self.lock:
                        # A read can complete after reconnecting to the same COM
                        # name. Never feed that old session into the new engine.
                        if generation != self.generation or self.handle is not connection:
                            break
                        for byte in chunk:
                            if byte == 10:
                                if not discard and buffer:
                                    self._line(bytes(buffer))
                                buffer.clear()
                                discard = False
                            elif not discard:
                                buffer.append(byte)
                                if len(buffer) > 8192:
                                    buffer.clear()
                                    discard = True
            except (serial.SerialException, OSError) as exc:
                with self.lock:
                    if self.port == port and generation == self.generation:
                        self.error = f"Không đọc được {port}: {exc}"
                        if (getattr(exc, "errno", None) in (5, 13) or
                                "access is denied" in str(exc).lower()):
                            self.error += ". Đóng Serial Monitor hoặc ứng dụng đang giữ cổng USB. Web sẽ tự thử lại."
                        self.engine.link_lost()
                        self.radar.reset()
            finally:
                with self.lock:
                    if connection:
                        connection.close()
                    if self.handle is connection:
                        self.handle, self.connected = None, False
            self.stop.wait(1.5)

    def _poll_lan(self, generation):
        target = self.lan_device()
        with self.lock:
            if generation != self.generation or self.port:
                return
            if target is not self.lan_target:
                self._disconnect()
                self.engine = EdgeEngine()
                self.engine.configure({"min_area": 6})
                self.sensor, self.received = {}, 0
                self.last_frame_received = None
                self.lan_target = target
            generation = self.generation
            after = self.lan_sequence
            if target is None:
                self.error = "Chọn ESP32-S3 thật trong Thiết lập kết nối để nhận dữ liệu qua Wi-Fi."
                return
        started = time.monotonic()
        try:
            data = target.people_frames(after)
            status, radar, frames, measured = (data.get(key) for key in ("sensor", "radar", "frames", "t_ms"))
            if (not isinstance(status, dict) or not isinstance(radar, dict)
                    or not isinstance(frames, list) or len(frames) > 5
                    or type(measured) is not int or not 0 <= measured <= 0xffffffff):
                raise ValueError("ESP32 trả dữ liệu cảm biến không hợp lệ.")
            boot = status.get("boot_id")
            if (status.get("type") != "sensor_status" or type(status.get("ready")) is not bool
                    or not isinstance(boot, str) or not 0 < len(boot) <= 64
                    or radar.get("boot_id") != boot or radar.get("type") != "radar_frame"):
                raise ValueError("ESP32 trả trạng thái cảm biến không hợp lệ.")
            edge = data.get("edge")
            sr05 = status.get("model") == "sr05"
            if (edge is not None or sr05 or status.get("firmware") == "smartir-tof-s3-3") and (
                    not isinstance(edge, dict) or not isinstance(edge.get("config"), dict)
                    or not isinstance(edge.get("events"), list)
                    or any(not isinstance(event, dict) or type(event.get("id")) is not int
                           or type(event.get("t_ms")) is not int for event in edge["events"])):
                raise ValueError("ESP32 trả trạng thái bộ đếm không hợp lệ.")
        except (OSError, RuntimeError, ValueError) as error:
            with self.lock:
                if generation != self.generation or self.lan_device() is not target:
                    return
                self.lan_errors += 1
                self.connected = False
                self.error = str(error)
                if self.lan_received_at is None or time.monotonic() - self.lan_received_at > 0.65:
                    if self.lan_edge is None:
                        self.engine.link_lost()
                    self.radar.reset()
            return
        now = time.monotonic()
        with self.lock:
            if generation != self.generation or self.lan_device() is not target:
                return
            self.lan_reads += 1
            self.lan_round_trip_ms = round((now - started) * 1000)
            if boot != self.lan_boot:
                self.engine.link_lost()
                self.radar.reset()
                self.lan_edge = None
                self.lan_event_times.clear()
                self.lan_boot, self.lan_sequence = boot, 0
            self.connected, self.error = True, ""
            self.lan_received_at = now
            self._packet(radar, now)
            if edge is None:
                self._packet(status, now)
            else:
                self.sensor = status
                previous_frame = self.lan_edge["frame"] if self.lan_edge is not None else None
                events, event_times = [], {}
                epoch = time.time()
                for event in edge["events"]:
                    age = (measured - event["t_ms"]) % 2**32 / 1000
                    stamp = self.lan_event_times.get(event["id"], epoch - age)
                    event_times[event["id"]] = stamp
                    events.append({**event, "time": stamp})
                self.lan_event_times = event_times
                self.lan_edge = {**edge, "frame": previous_frame, "fps": status.get("sample_hz", 0),
                                 "events": events, "source": "esp32",
                                 "background_valid": [value is not None for value in edge.get("background_mm", [])]}
            if not status["ready"]:
                if self.lan_edge is not None:
                    self.lan_edge["frame"] = None
                return
            for frame in frames:
                if (not isinstance(frame, dict) or frame.get("type") != ("sr05_frame" if sr05 else "tof_frame")
                        or frame.get("boot_id") != boot
                        or type(frame.get("seq")) is not int or not 0 <= frame["seq"] <= 0xffffffff
                        or (self.lan_sequence and not sequence_is_newer(frame["seq"], self.lan_sequence))
                        or type(frame.get("t_ms")) is not int or not 0 <= frame["t_ms"] <= 0xffffffff):
                    continue
                age = (measured - frame["t_ms"]) & 0xffffffff
                if age > MAX_FRAME_AGE * 1000:
                    continue
                try:
                    if self.lan_edge is None:
                        self._packet(frame, now - age / 1000)
                    else:
                        if sr05:
                            if any(type(value) is not int or not (value == 0 or 20 <= value <= 4000)
                                   for value in (frame.get("a_mm"), frame.get("b_mm"))):
                                continue
                        else:
                            frame_arrays(frame)
                        self.lan_edge["frame"] = frame
                        self.received += 1
                        self.last_frame_received = now - age / 1000
                except (ValueError, TypeError):
                    continue
                self.lan_sequence = frame["seq"]

    def _packet(self, packet, now=None):
        if packet.get("type") == "tof_frame":
            if self.engine.ingest(packet, now):
                self.received += 1
                self.last_frame_received = time.monotonic()
        elif packet.get("type") == "sensor_status":
            self.sensor = packet
            if packet.get("ready") is False and self.engine.quality != "disconnected":
                self.engine.link_lost()
        elif packet.get("type") == "radar_frame":
            self.radar.ingest(packet, now)

    def _line(self, line):
        try:
            packet = json.loads(line)
            if not isinstance(packet, dict):
                return
            self._packet(packet)
        except (ValueError, TypeError, UnicodeError):
            text = line.decode("utf-8", errors="replace")[:240]
            self.log.append(text)

    def snapshot(self):
        with self.lock:
            error = self.error
            wifi = self.lan_device is not None and self.port is None
            connected = self.connected
            if wifi:
                connected = (connected and self.lan_target is self.lan_device()
                             and time.monotonic() - self.lan_received_at <= MAX_FRAME_AGE)
            if (not wifi and connected and self.connected_at is not None and
                    self.last_frame_received is None and not self.sensor and
                    time.monotonic() - self.connected_at > 5):
                error = "Đã mở USB nhưng chưa nhận dữ liệu. Kiểm tra firmware và dây nối cảm biến."
            edge = self.engine.snapshot() if self.lan_edge is None else self.lan_edge.copy()
            if self.lan_edge is not None and (not connected or self.last_frame_received is None or
                    time.monotonic() - self.last_frame_received > MAX_FRAME_AGE):
                edge.update(quality="stale", room_valid=False, gate_clear=False, in_view_count=None)
            metrics = {"polls_ok": self.lan_reads, "polls_failed": self.lan_errors,
                       "last_poll_ms": self.lan_round_trip_ms if wifi and connected else None,
                       "frame_age_ms": (max(0, round(1000 * (time.monotonic() - self.last_frame_received)))
                                        if self.last_frame_received is not None else None)}
            return {"edge": edge, "connected": connected,
                    "usb_connected": not wifi and connected, "transport": "wifi" if wifi else "usb",
                    "device_url": self.lan_target.url if self.lan_target else None,
                    "port": self.port, "error": error, "sensor": dict(self.sensor),
                    "radar": self.radar.snapshot() if connected else {"status": "waiting"},
                    "received_frames": self.received, "link_metrics": metrics, "log": list(self.log)}


def handler_for(app, token, server_port):
    class Handler(BaseHTTPRequestHandler):
        def log_message(self, format, *args):
            pass

        def reply(self, status, payload, mime="application/json; charset=utf-8"):
            if isinstance(payload, (dict, list)):
                payload = json.dumps(payload, ensure_ascii=False, allow_nan=False).encode()
            self.send_response(status)
            self.send_header("Content-Type", mime)
            self.send_header("Content-Length", str(len(payload)))
            self.send_header("Cache-Control", "no-store")
            self.send_header("X-Content-Type-Options", "nosniff")
            self.send_header("Content-Security-Policy", "default-src 'self'; script-src 'self'; style-src 'self'; connect-src 'self'; frame-ancestors 'none'")
            self.end_headers()
            self.wfile.write(payload)

        def valid_host(self):
            return self.headers.get("Host") in (f"127.0.0.1:{server_port}", f"localhost:{server_port}")

        def do_GET(self):
            if not self.valid_host():
                return self.reply(403, {"error": "Local host only"})
            if self.path == "/api/status":
                return self.reply(200, app.snapshot())
            if self.path == "/api/session":
                return self.reply(200, {"token": token})
            if self.path == "/api/ports":
                return self.reply(200, [{"port": p.device, "description": p.description} for p in list_ports.comports()])
            files = {"/": ("index.html", "text/html; charset=utf-8"),
                     "/app.js": ("app.js", "text/javascript; charset=utf-8"),
                     "/style.css": ("style.css", "text/css; charset=utf-8")}
            if self.path not in files:
                return self.reply(404, {"error": "Not found"})
            name, mime = files[self.path]
            return self.reply(200, (ROOT / "web" / name).read_bytes(), mime)

        def do_POST(self):
            origin = self.headers.get("Origin")
            if (not self.valid_host() or self.headers.get("X-Local-Token") != token or
                    origin and origin not in (f"http://localhost:{server_port}", f"http://127.0.0.1:{server_port}")):
                return self.reply(403, {"error": "Invalid local session"})
            try:
                size = int(self.headers.get("Content-Length", "0"))
                if not 0 < size <= 1024:
                    raise ValueError("Yêu cầu quá lớn hoặc trống.")
                data = json.loads(self.rfile.read(size))
                if not isinstance(data, dict):
                    raise ValueError("Yêu cầu không hợp lệ.")
                if self.path == "/api/connect":
                    app.connect(data.get("port"))
                elif self.path == "/api/disconnect":
                    app.disconnect()
                elif self.path == "/api/calibrate":
                    app.engine.calibration_start(data.get("empty_confirmed"))
                else:
                    return self.reply(404, {"error": "Not found"})
                return self.reply(200, {"ok": True})
            except (ValueError, TypeError) as exc:
                return self.reply(400, {"error": str(exc)})
    return Handler


def main():
    parser = argparse.ArgumentParser()
    parser.add_argument("--port", type=int, default=8766)
    parser.add_argument("--serial-port")
    args = parser.parse_args()
    app = PeopleApp()
    server = ThreadingHTTPServer(("127.0.0.1", args.port), handler_for(app, secrets.token_urlsafe(32), args.port))
    if args.serial_port:
        app.connect(args.serial_port)
    print(f"People counting experiment: http://127.0.0.1:{args.port}", flush=True)
    try:
        server.serve_forever()
    except KeyboardInterrupt:
        pass
    finally:
        server.server_close()
        app.close()


if __name__ == "__main__":
    main()
