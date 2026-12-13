import json
from pathlib import Path
import sys
import unittest

sys.path.insert(0, str(Path(__file__).resolve().parents[1] / "tools"))
from check_saved_replay import compare


class SavedReplayTest(unittest.TestCase):
    def test_comparison_checks_identity_order_status_and_numbers(self):
        fixtures = [
            {"id": 0, "status": "accepted", "features": [75, .3, 2, .25, .82, .01], "bp": [123, 78]},
            {"id": 1, "status": "feature_rejected", "features": None, "bp": None},
        ]
        reference = {"schema": 1, "suite": "fixture", "cases": fixtures}
        rows = [dict(row, suite="fixture", elapsed_us=9, min_internal_heap_bytes=32) for row in fixtures]
        end = {"suite": "fixture", "complete": 2}

        def logs(records):
            return ["PPG_BENCH " + json.dumps(row) for row in records]

        result = compare(reference, logs(rows + [end]))
        self.assertEqual(result["max_elapsed_us"], 9)
        self.assertEqual(result["cases"], 2)
        with self.assertRaises(ValueError):
            compare(reference, logs(rows[::-1] + [end]))
        with self.assertRaises(ValueError):
            compare(reference, logs(rows))
        with self.assertRaises(ValueError):
            compare(reference, logs([dict(rows[0], bp=[124, 78]), rows[1], end]))
        with self.assertRaises(ValueError):
            compare(reference, logs([dict(rows[0], suite="old"), rows[1], end]))
        with self.assertRaises(ValueError):
            compare(reference, logs([rows[0], dict(rows[1], bp=[123, 78]), end]))


if __name__ == "__main__":
    unittest.main()
