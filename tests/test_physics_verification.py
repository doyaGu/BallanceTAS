"""Checks for full-record comparisons; no game installation is needed."""

import importlib.util
import json
from pathlib import Path
import tempfile
import unittest

spec = importlib.util.spec_from_file_location(
    "compare_runs", Path(__file__).resolve().parents[1] / "tools/physics-verification/compare_runs.py")
compare_runs = importlib.util.module_from_spec(spec)
spec.loader.exec_module(compare_runs)


class PhysicsVerificationTest(unittest.TestCase):
    def setUp(self):
        self.directory = tempfile.TemporaryDirectory()
        self.addCleanup(self.directory.cleanup)
        self.root = Path(self.directory.name)

    def run_file(self, name, velocity="1", *, count=1, indices=(0,), finished=True, finish_event=True):
        directory = self.root / name
        directory.mkdir()
        trace = "".join(f"{i} | 3.78787875 | IDLE | (0,0,0) | ({velocity},0,0) | 1 | (0,0,0)\n"
                        for i in indices)
        (directory / "trace.txt").write_text(trace, encoding="utf-8")
        result = {"ok": True, "finished": finished, "finish_frame": count,
                  "live_frames": count, "validation_start_frame": 0,
                  "record_sha256": "a" * 64,
                  "events": [{"name": "level_finish", "frame": count}] if finish_event else []}
        path = directory / "result.json"
        path.write_text(json.dumps(result), encoding="utf-8")
        return path

    def test_equivalent_binary32_decimals_match(self):
        report = compare_runs.compare(self.run_file("a"), self.run_file("b", "1.00000001"))
        self.assertTrue(report["identical"])

    def test_one_ulp_difference_fails(self):
        report = compare_runs.compare(self.run_file("a"), self.run_file("b", "1.0000001192092896"))
        self.assertFalse(report["identical"])
        self.assertEqual(report["divergent_frames"], 1)
        self.assertEqual(report["first_difference"]["changes"][0]["field"], "velocity.x")

    def test_matching_truncated_traces_fail(self):
        report = compare_runs.compare(self.run_file("a", count=2), self.run_file("b", count=2))
        self.assertFalse(report["identical"])
        self.assertTrue(any("all captured frames" in error for error in report["failures"]))

    def test_matching_frame_gaps_fail(self):
        with self.assertRaisesRegex(ValueError, "expected frame 1"):
            compare_runs.compare(self.run_file("a", count=2, indices=(0, 2)),
                                 self.run_file("b", count=2, indices=(0, 2)))

    def test_matching_unfinished_runs_fail(self):
        report = compare_runs.compare(self.run_file("a", finished=False),
                                      self.run_file("b", finished=False))
        self.assertFalse(report["identical"])

    def test_finish_flag_requires_game_event(self):
        report = compare_runs.compare(self.run_file("a", finish_event=False),
                                      self.run_file("b", finish_event=False))
        self.assertFalse(report["identical"])


if __name__ == "__main__":
    unittest.main()
