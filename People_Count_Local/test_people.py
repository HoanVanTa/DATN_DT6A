import json
import threading
import time
import unittest
from http.server import ThreadingHTTPServer
from urllib.request import Request, urlopen
from urllib.error import HTTPError

from edge import EdgeEngine, frame_arrays
from people_server import PeopleApp, handler_for


class Scene:
    def __init__(self):
        self.engine = EdgeEngine()
        self.engine.configure({"min_area": 6})
        self.seq = 0
        self.now = time.monotonic()

    def send(self, patches=(), invalid=(), boot="test-boot"):
        self.seq += 1
        self.now += 0.2
        packet = {"type": "tof_frame", "boot_id": boot, "seq": self.seq,
                  "t_ms": self.seq * 200, "distance_mm": [2200] * 64,
                  "target_status": [5] * 64, "nb_target_detected": [1] * 64}
        for rows, cols, depth in patches:
            for r in rows:
                for c in cols:
                    packet["distance_mm"][r * 8 + c] = depth
        for z in invalid:
            packet["target_status"][z] = 255
            packet["nb_target_detected"][z] = 0
        self.engine.ingest(packet, now=self.now)
        return self.engine.snapshot(now=self.now), packet

    def calibrate(self):
        self.send()
        self.engine.calibration_start(True)
        for _ in range(45):
            self.send()
        return self.send()[0]

    def doorway(self, count=0, forward=True):
        self.calibrate()
        self.engine.configure({"mode": "doorway", "axis": "col", "entry_low_to_high": forward})
        self.engine.initialize_room(count, True)

    def walk(self, columns):
        for column in columns:
            patches = [] if column is None else [(range(2, 5), range(column, column + 2), 1000)]
            state, _ = self.send(patches)
        return state


class EdgeTests(unittest.TestCase):
    def test_direction_trial_learns_reversed_rows_and_enables_real_passages(self):
        scene = Scene()
        scene.engine.configure({"min_area": 3})
        scene.calibrate()
        scene.engine.start_direction_trial()
        rows = [7, 7, 6, 5, 4, 3, 2, 1, 0, 0]

        def walk_rows(path):
            for row in path:
                scene.send([(range(row, row + 1), range(2, 5), 1000)])
            for _ in range(7):
                state, _ = scene.send()
            return state

        trial = walk_rows(rows)
        self.assertEqual(trial["direction_trial"], {
            "state": "ready", "config": {"axis": "row", "entry_low_to_high": False},
        })
        self.assertIsNone(trial["room_count"])
        self.assertEqual(scene.engine.apply_direction_trial(), {"axis": "row", "entry_low_to_high": False})
        scene.engine.initialize_room(0, True)
        entered = walk_rows(rows)
        self.assertEqual((entered["entered"], entered["exited"], entered["room_count"]), (1, 0, 1))
        exited = walk_rows(reversed(rows))
        self.assertEqual((exited["entered"], exited["exited"], exited["room_count"]), (1, 1, 0))

    def test_direction_trial_does_not_learn_a_turn_or_a_diagonal(self):
        for diagonal in (False, True):
            with self.subTest(diagonal=diagonal):
                scene = Scene()
                scene.calibrate()
                scene.engine.start_direction_trial()
                if diagonal:
                    for start in (0, 0, 1, 2, 3, 4, 5, 5):
                        scene.send([(range(start, start + 3), range(start, start + 3), 1000)])
                else:
                    scene.walk([0, 0, 1, 2, 3, 2, 1, 0, 0])
                state = scene.walk([None] * 7)
                self.assertEqual(state["direction_trial"]["state"], "failed")
                with self.assertRaises(ValueError):
                    scene.engine.apply_direction_trial()

    def test_direction_trial_cannot_reuse_measurements_after_a_gap(self):
        scene = Scene()
        scene.calibrate()
        scene.engine.start_direction_trial()
        scene.walk([0, 0, 1, 2, 3])
        scene.seq += 4
        state = scene.walk([4, 5, 6, 6] + [None] * 7)
        self.assertIsNone(state["direction_trial"])
        with self.assertRaises(ValueError):
            scene.engine.apply_direction_trial()

    def test_doorway_measured_path_counts_once_each_way_with_track_history(self):
        scene = Scene()
        scene.doorway()
        approach = scene.walk([0, 0, 1, 2, 3])
        self.assertTrue(approach['doorway_pending'])
        self.assertEqual(approach['room_count'], 0)
        arrived = scene.walk([4, 5, 6, 6, 6])
        self.assertEqual((arrived['room_count'], arrived['entered'], arrived['exited']), (1, 1, 0))
        self.assertFalse(arrived['doorway_pending'])
        self.assertEqual(arrived['events'][-1]['track_id'], arrived['tracks'][0]['id'])
        self.assertIn([3., 3.5], arrived['tracks'][0]['trail'])
        departed = scene.walk([6, 5, 4, 3, 2, 1, 0, 0])
        self.assertEqual((departed['room_count'], departed['entered'], departed['exited']), (0, 1, 1))
        self.assertTrue(departed['room_valid'])

    def test_doorway_reversed_direction(self):
        scene = Scene()
        scene.doorway(forward=False)
        state = scene.walk([6, 6, 5, 4, 3, 2, 1, 0, 0])
        self.assertEqual((state['room_count'], state['entered'], state['exited']), (1, 1, 0))

    def test_turning_back_does_not_count_or_invalidate(self):
        scene = Scene()
        scene.doorway()
        state = scene.walk([0, 0, 1, 2, 3, 2, 1, 0, 0, None, None, None, None])
        self.assertEqual((state['room_count'], state['entered'], state['exited']), (0, 0, 0))
        self.assertTrue(state['room_valid'])
        self.assertFalse(state['doorway_pending'])

    def test_loss_at_gate_withholds_room_count_until_reconfirmed(self):
        scene = Scene()
        scene.doorway(2)
        state = scene.walk([0, 0, 1, 2, 3, None, None, None, None, None, None, None])
        self.assertFalse(state['room_valid'])
        self.assertEqual(state['room_issue'], 'lost_at_gate')
        self.assertEqual(state['events'][-1]['kind'], 'uncertain')
        state = scene.walk([6, 6, 6, 6])
        self.assertFalse(state['room_valid'])
        self.assertEqual((state['entered'], state['exited']), (0, 0))
        with self.assertRaisesRegex(ValueError, 'vùng cửa trống'):
            scene.engine.initialize_room(2, True)

    def test_doorway_never_counts_an_exit_below_zero(self):
        scene = Scene()
        scene.doorway()
        state = scene.walk([6, 6, 5, 4, 3, 2, 1, 0, 0])
        self.assertFalse(state['room_valid'])
        self.assertEqual(state['room_issue'], 'exit_at_zero')
        self.assertEqual((state['room_count'], state['exited']), (0, 0))

    def test_missing_frames_do_not_bridge_the_gate(self):
        scene = Scene()
        scene.doorway(1)
        scene.walk([0, 0, 1, 2, 3])
        scene.seq += 4
        state = scene.walk([5, 6, 6])
        self.assertFalse(state['room_valid'])
        self.assertEqual(state['room_issue'], 'signal_gap')
        self.assertEqual((state['room_count'], state['entered']), (1, 0))

    def test_empty_then_one_then_two_separated_candidates(self):
        scene = Scene()
        self.assertEqual(scene.calibrate()["in_view_count"], 0)
        left = (range(2, 5), range(0, 2), 1000)
        right = (range(2, 5), range(6, 8), 1150)
        for _ in range(6):
            state, _ = scene.send([left])
        self.assertEqual(state["in_view_count"], 1)
        for _ in range(6):
            state, _ = scene.send([left, right])
        self.assertEqual(state["in_view_count"], 2)
        self.assertFalse(state["human_classifier"])
        self.assertFalse(state["room_valid"])

    def test_known_merge_remains_unknown_instead_of_becoming_one(self):
        scene = Scene()
        scene.calibrate()
        for _ in range(6):
            scene.send([(range(2, 5), range(0, 2), 1000), (range(2, 5), range(6, 8), 1000)])
        for _ in range(20):
            state, _ = scene.send([(range(2, 5), range(0, 8), 1000)])
            self.assertIsNone(state["in_view_count"])
        self.assertEqual(state["quality"], "ambiguous")

    def test_missing_or_stale_data_is_unknown(self):
        scene = Scene()
        scene.calibrate()
        state, _ = scene.send(invalid=range(64))
        self.assertIsNone(state["in_view_count"])
        self.assertEqual(state["quality"], "low_quality")
        state = scene.engine.snapshot(now=scene.now + 4)
        self.assertIsNone(state["in_view_count"])
        self.assertEqual(state["quality"], "stale")

    def test_restart_requires_recalibration_and_duplicate_frame_is_ignored(self):
        scene = Scene()
        scene.calibrate()
        state, packet = scene.send(boot="new-boot")
        self.assertEqual(state["quality"], "uncalibrated")
        self.assertIsNone(state["in_view_count"])
        self.assertFalse(scene.engine.ingest(packet, now=scene.now))

    def test_invalid_packet_and_unconfirmed_calibration_rejected(self):
        scene = Scene()
        _, packet = scene.send()
        packet["distance_mm"] = [1, 2]
        with self.assertRaises(ValueError):
            frame_arrays(packet)
        with self.assertRaises(ValueError):
            scene.engine.calibration_start(False)

    def test_missing_baseline_cells_can_connect_foreground_seeds(self):
        scene = Scene()
        scene.calibrate()
        for r in range(2, 5):
            for c in (2, 3):
                scene.engine.background_mask[r * 8 + c] = False
        for _ in range(6):
            state, _ = scene.send([(range(2, 5), range(1, 5), 1100)])
        self.assertEqual(state["in_view_count"], 1)
        self.assertEqual(len(state["clusters"]), 1)

    def test_fragmented_foreground_is_not_reported_as_zero(self):
        scene = Scene()
        scene.calibrate()
        for _ in range(10):
            state, _ = scene.send([(range(1), range(3), 1000)])
        self.assertIsNone(state["in_view_count"])
        self.assertEqual(state["quality"], "fragmented")

    def test_unstable_background_rejected(self):
        scene = Scene()
        scene.send()
        scene.engine.calibration_start(True)
        for i in range(45):
            scene.send([(range(8), range(8), 1000 if i % 2 else 2200)])
        self.assertIsNone(scene.send()[0]["in_view_count"])
        self.assertIsNone(scene.engine.background)


class LocalServerTests(unittest.TestCase):
    def test_live_api_requires_session_for_mutations_and_serves_no_demo_data(self):
        app = PeopleApp()
        server = ThreadingHTTPServer(("127.0.0.1", 0), handler_for(app, "test-token", 0))
        port = server.server_address[1]
        server.RequestHandlerClass = handler_for(app, "test-token", port)
        thread = threading.Thread(target=server.serve_forever, daemon=True)
        thread.start()
        base = f"http://127.0.0.1:{port}"
        try:
            with urlopen(base + "/api/status") as response:
                state = json.load(response)
            self.assertIsNone(state["edge"]["in_view_count"])
            self.assertIsNone(state["edge"]["frame"])
            request = Request(base + "/api/disconnect", data=b"{}", method="POST")
            with self.assertRaises(HTTPError) as context:
                urlopen(request)
            self.assertEqual(context.exception.code, 403)
            context.exception.close()
            request.add_header("X-Local-Token", "test-token")
            with urlopen(request) as response:
                self.assertTrue(json.load(response)["ok"])
            request = Request(base + "/api/calibrate", data=b'{"empty_confirmed":true}',
                              headers={"X-Local-Token": "test-token"}, method="POST")
            with self.assertRaises(HTTPError) as context:
                urlopen(request)
            self.assertEqual(context.exception.code, 400)
            context.exception.close()
            with urlopen(base) as response:
                self.assertIn("Thử đếm người", response.read().decode())
        finally:
            server.shutdown()
            server.server_close()
            app.close()
            thread.join(timeout=2)


if __name__ == "__main__":
    unittest.main()
