"""Compare ESP32 saved-window replay telemetry with the laptop reference."""

import argparse
import json
import math
from pathlib import Path

PREFIX = "PPG_BENCH "


def read_records(lines):
    return [json.loads(line.split(PREFIX, 1)[1]) for line in lines if PREFIX in line]


def compare(reference, lines):
    if reference["schema"] != 1:
        raise ValueError("Unsupported saved-replay reference schema")
    cases = reference["cases"]
    suite = reference["suite"]
    records = read_records(lines)
    if len(records) != len(cases) + 1 or records[-1] != {"suite": suite, "complete": len(cases)}:
        raise ValueError("Expected one complete replay run matching this fixture")
    max_differences = {"features": 0.0, "bp": 0.0}
    elapsed, heaps = [], []
    for target, actual in zip(cases, records[:-1]):
        case = target["id"]
        if (actual.get("suite"), actual.get("id"), actual.get("status")) != (suite, case, target["status"]):
            raise ValueError(f"Fixture, order, or status mismatch at case {case}")
        for key, limit in (("features", 1e-4), ("bp", 0.1)):
            expected, observed = target[key], actual[key]
            if expected is None:
                if observed is not None:
                    raise ValueError(f"Unexpected {key} at case {case}")
                continue
            if not isinstance(observed, list) or len(observed) != len(expected):
                raise ValueError(f"Invalid {key} at case {case}")
            for left, right in zip(expected, observed):
                if (type(right) not in (int, float) or not math.isfinite(right)
                        or not math.isclose(left, right, abs_tol=limit,
                                            rel_tol=1e-4 if key == "features" else 0.0)):
                    raise ValueError(f"Numerical difference in {key} at case {case}: {left} vs {right}")
                max_differences[key] = max(max_differences[key], abs(left - right))
        timing, heap = actual.get("elapsed_us"), actual.get("min_internal_heap_bytes")
        if type(timing) is not int or timing < 0 or type(heap) is not int or heap <= 0:
            raise ValueError(f"Missing ESP32 timing or heap data at case {case}")
        elapsed.append(timing)
        heaps.append(heap)
    return {"cases": len(cases), "max_feature_difference": max_differences["features"],
            "max_prediction_difference_mmhg": max_differences["bp"], "max_elapsed_us": max(elapsed),
            "minimum_internal_heap_bytes": min(heaps)}


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("reference", type=Path)
    parser.add_argument("serial_log", type=Path)
    args = parser.parse_args()
    try:
        reference = json.loads(args.reference.read_text())
        with args.serial_log.open(errors="replace") as lines:
            result = compare(reference, lines)
    except (OSError, ValueError, KeyError, TypeError) as error:
        parser.exit(1, f"{error}\n")
    print(json.dumps(result, indent=2))


if __name__ == "__main__":
    main()
