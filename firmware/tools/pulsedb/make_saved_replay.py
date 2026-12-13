"""Freeze local PulseDB windows and generate the ESP32 replay fixture and laptop reference."""

import argparse
import hashlib
import json
import os
from pathlib import Path
import subprocess
import sys
import tempfile

import numpy as np

from input_data import SOURCE, NativeFeatures, iter_subject, resample_125hz
from official_cohort import load_cohort

sys.path.insert(0, str(Path(__file__).resolve().parents[1]))
from check_saved_replay import read_records
from pack_model import emit_model, float_literal

FIXTURE = "ppg_saved_fixture.h"


def fixture_text(model, windows, suite):
    waveforms = []
    for window in windows:
        lines = []
        for index in range(0, len(window), 8):
            lines.append("        " + ", ".join(float_literal(float(x)) for x in window[index:index + 8]) + ",")
        waveforms.append("    {\n" + "\n".join(lines) + "\n    },")
    return (
        "/* Local test fixture. Generated from PulseDB and a frozen candidate. */\n"
        "#ifdef PPG_SAVED_MODEL_DEFINITION\n" + emit_model(model)
        + f'#else\nstatic const char saved_suite[] = "{suite}";\n'
        + "static const float saved_windows[][PPG_WINDOW_SAMPLES] = {\n"
        + "\n".join(waveforms) + "\n};\n#endif\n"
    )


def export_fixture(subject_dir, manifest, benchmark, output):
    plan = load_cohort(manifest)
    report = json.loads((benchmark / "report.json").read_text())
    if report["cohort"]["manifest_sha256"] != hashlib.sha256(manifest.read_bytes()).hexdigest():
        raise ValueError("The cohort manifest differs from the frozen benchmark")
    model = json.loads((benchmark / "candidate.json").read_text())
    windows, contexts = [], []
    with tempfile.TemporaryDirectory() as temporary:
        temp = Path(temporary)
        native = NativeFeatures(temp)
        for subject, indices in list(plan["splits"]["test"].items())[:3]:
            path = subject_dir / f"{subject}.mat"
            with path.open("rb") as file:
                digest = hashlib.file_digest(file, "sha256").hexdigest()
            if report["inputs_sha256"][subject] != digest:
                raise ValueError(f"{path.name} differs from the frozen benchmark")
            for row in iter_subject(path, 12, indices):
                if native.from_125hz(row.waveform) is not None:
                    windows.append(resample_125hz(row.waveform))
                    contexts.append({"subject": subject, "window": row.index})
                    break
            else:
                raise ValueError(f"No accepted replay window for {subject}")
        if not windows:
            raise ValueError("No accepted replay windows")
        windows.append(np.full(1000, .5, dtype=np.float32))
        contexts.append({"source": "synthetic flat signal"})
        digest = hashlib.sha256(emit_model(model).encode())
        for window in windows:
            digest.update(window.astype("<f4").tobytes())
        suite = digest.hexdigest()
        header = fixture_text(model, windows, suite)
        (temp / FIXTURE).write_text(header)
        executable = temp / "saved_replay"
        subprocess.run(
            [os.environ.get("CC", "cc"), "-std=c11", "-O2", "-Wall", "-Wextra", "-Werror",
             "-DPPG_SAVED_REPLAY=1", "-I", str(temp), "-I", str(SOURCE),
             str(SOURCE / "ppg_saved_replay.c"), str(SOURCE / "ppg_model.c"),
             "-lm", "-o", str(executable)],
            check=True,
        )
        serial = subprocess.check_output([str(executable)], text=True)
        cases = read_records(serial.splitlines())
        if (len(cases) != len(windows) + 1 or cases[-1] != {"suite": suite, "complete": len(windows)}
                or [case["status"] for case in cases[:-1]] != ["accepted"] * (len(windows) - 1) + ["feature_rejected"]):
            raise ValueError("Laptop replay did not produce the expected accepted and rejected cases")
    reference = {"schema": 1, "suite": suite, "sample_rate_hz": 100, "window_samples": 1000,
                 "cases": [dict(case, input=context) for case, context in zip(cases[:-1], contexts)]}
    output.mkdir(parents=True, exist_ok=True)
    for path, contents in ((output / "reference.json", json.dumps(reference, indent=2) + "\n"),
                           (output / "laptop.log", serial), (SOURCE / FIXTURE, header)):
        with tempfile.NamedTemporaryFile(mode="w", dir=path.parent, delete=False) as staged:
            staged.write(contents)
            staged_path = Path(staged.name)
        staged_path.replace(path)
    return reference


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("subjects", type=Path)
    parser.add_argument("cohort", type=Path)
    parser.add_argument("benchmark", type=Path)
    parser.add_argument("output", type=Path)
    args = parser.parse_args()
    try:
        reference = export_fixture(args.subjects, args.cohort, args.benchmark, args.output)
    except (OSError, ValueError, KeyError, subprocess.CalledProcessError) as error:
        parser.exit(1, f"{error}\n")
    print(f"Saved {len(reference['cases'])} windows and laptop reference in {args.output}")


if __name__ == "__main__":
    main()
