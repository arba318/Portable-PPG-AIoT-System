"""Validate the actual shared C encoder using synthetic capture records."""

import json
import subprocess
import sys


def main():
    output = subprocess.check_output([sys.argv[1], "--fixture"], text=True)
    accepted, rejected = map(json.loads, output.splitlines())
    assert accepted["type"] == rejected["type"] == "ppg_window"
    assert accepted["schema_version"] == rejected["schema_version"] == 1
    assert (accepted["window_id"], rejected["window_id"]) == (1, 2)
    assert accepted["accepted"] is True and accepted["quality"] == "accepted"
    assert accepted["sample_rate_hz"] == 100 and accepted["sample_period_us"] == 10_000
    assert accepted["sample_count"] == len(accepted["samples"]) == 1000
    assert accepted["samples"][0] == [18000, 25000]
    assert accepted["samples"][40] == [18200, 25320]
    assert accepted["first_sample_device_us"] == 500_000
    assert accepted["observed_span_us"] == 9_990_000
    assert rejected["accepted"] is False and rejected["quality"] == "fifo_overflow"
    assert rejected["sample_count"] == 10 and rejected["lost_samples_lower_bound"] == 31
    assert "samples" not in rejected
    print("PPG serial record tests passed.")


if __name__ == "__main__":
    main()
