"""Experimental ToF tracking. Counts geometric candidates, not a trained human classifier."""
from collections import deque
from dataclasses import dataclass, field
import math
import threading
import time
import warnings

import numpy as np
from scipy.optimize import linear_sum_assignment
from sklearn.cluster import DBSCAN


def frame_arrays(packet):
    if packet.get("type") != "tof_frame":
        raise ValueError("Không phải khung ToF.")
    values = []
    for key, low, high in (("distance_mm", -1000, 10000), ("target_status", 0, 255),
                           ("nb_target_detected", 0, 4)):
        array = packet.get(key)
        if not isinstance(array, list) or len(array) != 64:
            raise ValueError(f"{key} phải có 64 phần tử.")
        if any(type(v) is not int or not low <= v <= high for v in array):
            raise ValueError(f"{key} chứa giá trị không hợp lệ.")
        values.append(np.array(array, dtype=float))
    if type(packet.get("seq")) is not int or not 0 <= packet["seq"] < 2**32:
        raise ValueError("Thiếu số thứ tự khung hợp lệ.")
    if type(packet.get("t_ms")) is not int or not 0 <= packet["t_ms"] < 2**32:
        raise ValueError("Thiếu thời gian đo.")
    if not isinstance(packet.get("boot_id"), str) or not 1 <= len(packet["boot_id"]) <= 64:
        raise ValueError("Thiếu phiên khởi động của cảm biến.")
    return values


def door_side(coordinate):
    return "low" if coordinate < 2.5 else "high" if coordinate > 4.5 else None


@dataclass
class DirectionTrial:
    deadline: float
    track_id: int | None = None
    points: list = field(default_factory=list)
    config: dict | None = None
    error: str | None = None

    @property
    def active(self):
        return self.config is None and self.error is None

    def finish(self):
        points = np.array(self.points)
        if len(points) >= 5:
            travel = np.abs(points[-2:].mean(axis=0) - points[:2].mean(axis=0))
            axis = int(np.argmax(travel))
            sides = [door_side(point[axis]) for point in points]
            start, end = sides[0], sides[-1]
            if (travel[axis] > 1.5 * travel[1 - axis] and start and end and start != end
                    and sides[1] == start and sides[-2] == end):
                first_end = sides.index(end)
                if None in sides[2:first_end] and start not in sides[first_end:]:
                    self.config = {"axis": ("row", "col")[axis], "entry_low_to_high": start == "low"}
                    return
        self.error = ("Chưa thấy một lượt đi hết hai phía. Đi chậm qua giữa vùng quét. "
                      "Nếu đường đi nằm chéo trên lưới 8×8, xoay cảm biến cho thẳng rồi lấy nền lại.")

    def snapshot(self):
        if self.error:
            return {"state": "failed", "message": self.error}
        if self.config:
            return {"state": "ready", "config": dict(self.config)}
        return {"state": "tracking" if self.points else "waiting"}


@dataclass
class Track:
    identity: int
    x: np.ndarray
    p: np.ndarray
    seen: float
    hits: int = 1
    streak: int = 1
    area: int = 0
    box: list = field(default_factory=list)
    side: str | None = None
    pending_side: str | None = None
    side_hits: int = 0
    gate_seen: bool = False
    measured: np.ndarray | None = None
    trail: deque = field(default_factory=lambda: deque(maxlen=14))

    def predict(self, dt):
        f = np.eye(6)
        f[:3, 3:] = np.eye(3) * dt
        q = np.zeros((6, 6))
        for axis, acceleration in enumerate((1.5, 1.5, 500.0)):
            a = acceleration**2
            q[axis, axis] = a * dt**4 / 4
            q[axis + 3, axis + 3] = a * dt**2
            q[axis, axis + 3] = q[axis + 3, axis] = a * dt**3 / 2
        self.x = f @ self.x
        self.p = f @ self.p @ f.T + q

    def update(self, detection, now):
        h = np.zeros((3, 6))
        h[:, :3] = np.eye(3)
        r = np.diag([0.15, 0.15, 80.0**2])
        innovation = detection["center"] - h @ self.x
        s = h @ self.p @ h.T + r
        k = np.linalg.solve(s, h @ self.p).T
        self.x += k @ innovation
        eye = np.eye(6) - k @ h
        self.p = eye @ self.p @ eye.T + k @ r @ k.T
        self.seen = now
        self.measured = detection["center"]
        self.hits += 1
        self.streak += 1
        self.area, self.box = detection["area"], detection["box"]


class EdgeEngine:
    def __init__(self):
        self.lock = threading.RLock()
        self.config = {"eps": 1.5, "depth_scale_mm": 250.0, "min_area": 3,
                       "foreground_mm": 300, "mode": "view", "axis": "row", "entry_low_to_high": True}
        self.boot_id = None
        self.last_seq = None
        self.last_t_ms = None
        self.last_at = None
        self.frame = None
        self.background = None
        self.background_mask = np.zeros(64, dtype=bool)
        self.foreground = np.zeros(64, dtype=bool)
        self.calibration = None
        self.direction_trial = None
        self.message = "Kết nối board rồi lấy nền khi vùng nhìn trống."
        self.tracks = []
        self.next_id = 1
        self.detections = []
        self.count = None
        self.valid_zones = 0
        self.quality = "disconnected"
        self.ambiguous = False
        self.merge_hold = False
        self.room_count = None
        self.room_valid = False
        self.room_revision = 0
        self.room_issue = None
        self.fragment_streak = 0
        self.entered = self.exited = 0
        self.events = deque(maxlen=100)
        self.fps = 0.0
        self.dropped = 0

    def calibration_start(self, empty_confirmed):
        with self.lock:
            if empty_confirmed is not True:
                raise ValueError("Cần xác nhận cảm biến cố định và vùng nhìn trống.")
            if self.last_at is None or time.monotonic() - self.last_at > 3:
                raise ValueError("Chưa có khung ToF mới từ board.")
            self.calibration = []
            self.direction_trial = None
            self.background = None
            self.tracks.clear()
            self.detections.clear()
            self.count = None
            self._invalidate_room("recalibrated")
            self.merge_hold = False
            self.fragment_streak = 0
            self.foreground[:] = False
            self.message = "Đang lấy 45 khung nền; giữ nguyên cảm biến và cảnh trống."

    def configure(self, changes):
        allowed = set(self.config)
        if set(changes) - allowed:
            raise ValueError("Tham số thuật toán không hợp lệ.")
        new = {**self.config, **changes}
        if new["mode"] not in ("view", "doorway") or new["axis"] not in ("row", "col"):
            raise ValueError("Chọn chế độ và trục phù hợp.")
        if type(new["entry_low_to_high"]) is not bool:
            raise ValueError("Hướng đi vào phải là boolean.")
        for key, lo, hi in (("eps", 1.0, 2.0), ("depth_scale_mm", 80, 800),
                            ("min_area", 2, 12), ("foreground_mm", 100, 1000)):
            if type(new[key]) not in (int, float) or not math.isfinite(new[key]) or not lo <= new[key] <= hi:
                raise ValueError(f"{key} ngoài phạm vi thử nghiệm.")
        new["min_area"] = int(new["min_area"])
        with self.lock:
            if new == self.config:
                return
            self.config = new
            self.direction_trial = None
            self.tracks.clear()
            self.merge_hold = False
            self.fragment_streak = 0
            self._invalidate_room("config_changed")

    def start_direction_trial(self):
        with self.lock:
            state = self.snapshot()
            if not state["gate_clear"]:
                raise ValueError("Cần lấy nền và đợi vùng cửa trống trước khi đi thử.")
            self.configure({"mode": "view"})
            self.direction_trial = DirectionTrial(time.monotonic() + 30)

    def apply_direction_trial(self):
        with self.lock:
            state = self.snapshot()
            trial = state["direction_trial"]
            if not state["gate_clear"] or not trial or trial["state"] != "ready":
                raise ValueError("Cần hoàn thành lượt đi thử và đợi vùng cửa trống.")
            self.configure({"mode": "doorway", **trial["config"]})
            return trial["config"]

    def _observe_direction(self, now):
        trial = self.direction_trial
        if not trial or not trial.active:
            return
        if now >= trial.deadline:
            trial.error = "Hết 30 giây chờ lượt đi thử. Bấm bắt đầu rồi đi từ ngoài vào trong."
        elif self.ambiguous or len(self.detections) > 1:
            trial.error = "Có nhiều cụm trong vùng quét. Hãy thử lại với một người."
        elif len(self.detections) == 1:
            track = next((track for track in self.tracks if track.seen == now), None)
            if track is not None:
                if trial.track_id is not None and track.identity != trial.track_id:
                    trial.error = "Mất dấu người đi thử. Đi chậm hơn và giữ lối qua cửa thông thoáng."
                else:
                    trial.track_id = track.identity
                    trial.points.append(track.measured[:2])
        elif trial.points and self._gate_clear():
            trial.finish()

    def initialize_room(self, number, confirmed):
        with self.lock:
            if type(number) is not int or not 0 <= number <= 200:
                raise ValueError("Số người ban đầu phải từ 0 đến 200.")
            if confirmed is not True or self.config["mode"] != "doorway":
                raise ValueError("Cần chế độ cửa và xác nhận số người ban đầu đã kiểm tra.")
            if self.background is None or self.quality != "good":
                raise ValueError("Cần lấy nền và có dữ liệu tốt trước khi khởi tạo bộ đếm phòng.")
            if not self._gate_clear():
                raise ValueError("Đợi vùng cửa trống rồi mới xác nhận số người trong phòng.")
            self.room_count, self.room_valid = number, True
            self.room_revision += 1
            self.room_issue = None
            self.entered = self.exited = 0
            self.events.append({"kind": "initialize", "count": number, "time": time.time()})

    def _gate_clear(self):
        return self.count == 0 and not self.tracks and int(self.foreground.sum()) < 3

    def _invalidate_room(self, reason, track=None):
        if self.room_valid:
            self.room_issue = reason
            self.events.append({"kind": "uncertain", "reason": reason,
                                "track_id": track.identity if track else None,
                                "count": None, "time": time.time()})
        self.room_valid = False

    def link_lost(self):
        with self.lock:
            self.quality = "disconnected"
            self.count = None
            self._invalidate_room("signal_gap")
            self.direction_trial = None
            self.tracks.clear()

    def _cluster(self, distances, valid):
        delta = self.background - distances
        threshold = np.where(self.foreground, self.config["foreground_mm"] * 2 / 3, self.config["foreground_mm"])
        self.foreground = valid & self.background_mask & (delta > threshold)
        # Unknown background cells may connect measured foreground seeds only
        # when their current ranges agree. Known background stays excluded.
        # This avoids breaking a person into pieces at holes in the baseline.
        zones = np.flatnonzero(self.foreground | (valid & ~self.background_mask))
        if int(self.foreground.sum()) < 3:
            return []
        features = np.column_stack((zones // 8, zones % 8, distances[zones] / self.config["depth_scale_mm"]))
        labels = DBSCAN(eps=self.config["eps"], min_samples=2, n_jobs=1).fit_predict(features)
        detections = []
        for label in sorted(set(labels) - {-1}):
            subset = zones[labels == label]
            if len(subset) < self.config["min_area"] or int(self.foreground[subset].sum()) < 3:
                continue
            rows, cols = subset // 8, subset % 8
            detections.append({"center": np.array([rows.mean(), cols.mean(), np.median(distances[subset])]),
                               "area": len(subset), "box": [int(rows.min()), int(cols.min()), int(rows.max()), int(cols.max())],
                               "zones": subset.tolist()})
        return detections

    def _crossing(self, track, measured_center):
        # Kalman predicts association, but only measured points confirm a passage.
        track.trail.append([round(float(x), 2) for x in measured_center[:2]])
        coordinate = measured_center[0 if self.config["axis"] == "row" else 1]
        side = door_side(coordinate)
        if side is None:
            track.pending_side, track.side_hits = None, 0
            if track.side is not None:
                track.gate_seen = True
            return
        if track.pending_side == side:
            track.side_hits += 1
        else:
            track.pending_side, track.side_hits = side, 1
        if track.side_hits < 2:
            return
        previous, track.side = track.side, side
        saw_gate, track.gate_seen = track.gate_seen, False
        if previous is None or previous == side or track.hits < 3:
            return
        if self.config["mode"] != "doorway" or not self.room_valid:
            return
        if not saw_gate:
            self._invalidate_room("gate_skipped", track)
            return
        incoming = (previous == "low") == self.config["entry_low_to_high"]
        if incoming:
            self.entered += 1
            self.room_count += 1
        elif self.room_count > 0:
            self.exited += 1
            self.room_count -= 1
        else:
            self._invalidate_room("exit_at_zero", track)
            return
        self.events.append({"kind": "in" if incoming else "out", "track_id": track.identity,
                            "count": self.room_count, "time": time.time()})

    def _tracking(self, detections, now, dt):
        for t in self.tracks:
            t.predict(dt)
        merged_detections, merged_tracks = set(), set()
        for di, detection in enumerate(detections):
            r0, c0, r1, c1 = detection["box"]
            inside = [ti for ti, t in enumerate(self.tracks) if t.hits >= 3
                      and r0 - 0.6 <= t.x[0] <= r1 + 0.6 and c0 - 0.6 <= t.x[1] <= c1 + 0.6
                      and abs(t.x[2] - detection["center"][2]) < 600]
            if len(inside) > 1:
                merged_detections.add(di)
                merged_tracks.update(inside)
        if merged_detections:
            self.merge_hold = True
        elif len(detections) >= 2 or not detections:
            self.merge_hold = False
        self.ambiguous = bool(merged_detections or self.merge_hold)
        if self.ambiguous:
            self._invalidate_room("merged")
        track_indices = [i for i in range(len(self.tracks)) if i not in merged_tracks]
        detection_indices = [i for i in range(len(detections)) if i not in merged_detections]
        matched_t, matched_d = set(), set()
        if track_indices and detection_indices and not self.merge_hold:
            costs = np.zeros((len(track_indices), len(detection_indices)))
            scale = np.array([1, 1, 400])
            for a, ti in enumerate(track_indices):
                track = self.tracks[ti]
                for b, di in enumerate(detection_indices):
                    center = detections[di]["center"]
                    cost = np.linalg.norm((track.x[:3] - center) / scale)
                    if track.measured is not None and now - track.seen <= 0.65:
                        # Permit a measured nearby match when someone turns or stops.
                        cost = min(cost, np.linalg.norm((track.measured - center) / scale) + 0.55)
                    costs[a, b] = cost if cost <= 2.4 else 1e4
            aa, bb = linear_sum_assignment(costs)
            for a, b in zip(aa, bb):
                if costs[a, b] > 2.4:
                    continue
                ti, di = track_indices[a], detection_indices[b]
                self.tracks[ti].update(detections[di], now)
                self._crossing(self.tracks[ti], detections[di]["center"])
                matched_t.add(ti)
                matched_d.add(di)
        for ti, track in enumerate(self.tracks):
            if ti not in matched_t:
                track.streak = 0
                track.pending_side, track.side_hits = None, 0
                if track.gate_seen and now - track.seen > 0.65:
                    self._invalidate_room("lost_at_gate", track)
                    track.gate_seen = False
        if not self.merge_hold:
            for di in detection_indices:
                if di in matched_d:
                    continue
                d = detections[di]
                t = Track(self.next_id, np.r_[d["center"], [0, 0, 0]],
                          np.diag([0.3, 0.3, 10000, 4, 4, 250000]), now, area=d["area"], box=d["box"],
                          measured=d["center"])
                self.next_id += 1
                self._crossing(t, d["center"])
                self.tracks.append(t)
        self.tracks = [t for t in self.tracks if now - t.seen <= 1.2]
        warming = any(t.hits < 3 and now - t.seen <= 0.35 for t in self.tracks)
        temporarily_lost = any(t.hits >= 3 and now - t.seen > 0.6 for t in self.tracks)
        self.count = None if self.ambiguous or warming or temporarily_lost else sum(t.hits >= 3 and now - t.seen <= 0.6 for t in self.tracks)

    def ingest(self, packet, now=None):
        distances, statuses, targets = frame_arrays(packet)
        now = time.monotonic() if now is None else now
        valid = (targets > 0) & np.isin(statuses, [5, 9]) & (distances >= 20) & (distances <= 4000)
        with self.lock:
            boot = packet["boot_id"]
            if self.boot_id != boot:
                self.boot_id = boot
                self.last_seq = self.last_t_ms = None
                self.background = None
                self.calibration = None
                self.direction_trial = None
                self.tracks.clear()
                self.detections.clear()
                self.foreground[:] = False
                self.background_mask[:] = False
                self._invalidate_room("sensor_restart")
                self.merge_hold = False
                self.fragment_streak = 0
                self.message = "Board vừa khởi động: cần lấy lại nền."
            if self.last_seq is not None and packet["seq"] <= self.last_seq:
                return False
            gap = packet["seq"] - self.last_seq if self.last_seq is not None else 1
            if gap > 1:
                self.dropped += gap - 1
            elapsed = ((packet["t_ms"] - self.last_t_ms) % 2**32) / 1000 if self.last_t_ms is not None else 0.2
            if (self.last_at is not None and now - self.last_at > 2.5) or elapsed > 0.65:
                self._invalidate_room("signal_gap")
                self.direction_trial = None
                self.calibration = None
                self.tracks.clear()
            dt = min(max(elapsed, 0.02), 1.0)
            self.fps = 1 / elapsed if 0.03 < elapsed < 3 else self.fps
            self.last_seq, self.last_t_ms, self.last_at = packet["seq"], packet["t_ms"], now
            self.frame = packet
            self.valid_zones = int(valid.sum())
            if self.calibration is not None:
                self.calibration.append(np.where(valid & (statuses == 5), distances, np.nan))
                self.quality, self.count = "calibrating", None
                if len(self.calibration) >= 45:
                    stack = np.array(self.calibration)
                    with warnings.catch_warnings():
                        warnings.simplefilter("ignore", RuntimeWarning)
                        self.background = np.nanmedian(stack, axis=0)
                        spread = np.nanpercentile(stack, 90, axis=0) - np.nanpercentile(stack, 10, axis=0)
                    self.background_mask = (np.isfinite(stack).sum(axis=0) >= 30) & (spread < 150)
                    self.calibration = None
                    if self.background_mask.sum() < 40:
                        self.background = None
                        self.message = "Nền chưa đủ ổn định. Giữ cảm biến cố định và thử lại."
                    else:
                        self.message = "Đã lấy nền. Kết quả là ứng viên đối tượng, cần đối chiếu người thực tế."
                return True
            if self.background is None:
                self.quality, self.count = "uncalibrated", None
                return True
            coverage = int((valid & self.background_mask).sum()) / max(int(self.background_mask.sum()), 1)
            if coverage < 0.7 or self.valid_zones < 16:
                self.quality, self.count = "low_quality", None
                self._invalidate_room("low_quality")
                self.direction_trial = None
                self.tracks.clear()
                self.detections.clear()
                self.merge_hold = False
                self.fragment_streak = 0
                self.foreground[:] = False
                return True
            self.quality = "good"
            self.detections = self._cluster(distances, valid)
            self._tracking(self.detections, now, dt)
            if self.ambiguous:
                self.fragment_streak = 0
                self.quality = "ambiguous"
                self.message = "Các quỹ đạo vừa nhập cụm; chưa xác định chắc số đối tượng."
            elif not self.detections and int(self.foreground.sum()) >= 3:
                self.fragment_streak += 1
                if self.fragment_streak >= 3:
                    self._invalidate_room("fragmented")
                self.count = None
                self.quality = "fragmented"
                self.message = "Có ô gần hơn nền nhưng chưa gom thành cụm ổn định."
            else:
                self.fragment_streak = 0
                self.message = "Đang theo dõi cụm trong vùng nhìn; cần đối chiếu với người thực tế."
            self._observe_direction(now)
            return True

    def snapshot(self, now=None):
        now = time.monotonic() if now is None else now
        with self.lock:
            stale = self.last_at is None or now - self.last_at > 2.5
            if stale:
                self._invalidate_room("signal_gap")
            return {"algorithm": "Seeded depth DBSCAN + Kalman + optimal assignment", "human_classifier": False,
                    "quality": "stale" if stale else self.quality, "message": self.message,
                    "in_view_count": None if stale else self.count,
                    "room_count": self.room_count, "room_valid": self.room_valid and not stale,
                    "room_revision": self.room_revision,
                    "room_issue": self.room_issue,
                    "gate_clear": not stale and self.quality == "good" and self._gate_clear(),
                    "doorway_pending": self.room_valid and any(t.gate_seen for t in self.tracks),
                    "entered": self.entered, "exited": self.exited, "fps": round(self.fps, 1),
                    "valid_zones": self.valid_zones, "foreground_zones": int(self.foreground.sum()),
                    "background_zones": int(self.background_mask.sum()) if self.background is not None else 0,
                    "background_valid": self.background_mask.tolist() if self.background is not None else [False] * 64,
                    "background_mm": [int(x) if ok else None for x, ok in zip(self.background, self.background_mask)] if self.background is not None else [None] * 64,
                    "foreground_mask": self.foreground.tolist(),
                    "calibration_frames": len(self.calibration) if self.calibration is not None else None,
                    "direction_trial": self.direction_trial.snapshot() if not stale and self.direction_trial else None,
                    "dropped_frames": self.dropped, "config": dict(self.config), "frame": self.frame,
                    "clusters": [{"area": d["area"], "center": d["center"].tolist(), "zones": d["zones"]} for d in self.detections],
                    "tracks": [{"id": t.identity, "center": t.x[:3].tolist(), "box": t.box,
                                "trail": list(t.trail), "side": t.side, "crossing": t.gate_seen,
                                "confirmed": t.hits >= 3, "predicted": t.streak == 0 or now - t.seen > 0.35} for t in self.tracks],
                    "events": list(self.events)}
