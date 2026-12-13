"""Fit and verify a research candidate from PulseDB v1_0 VitalDB subject files."""

import argparse
from collections import Counter
import ctypes
import hashlib
import json
from pathlib import Path
import re
import shutil
import sys
import tempfile

import numpy as np
from sklearn.dummy import DummyRegressor
from sklearn.ensemble import RandomForestRegressor
from sklearn.linear_model import Ridge
from sklearn.preprocessing import StandardScaler
from sklearn.tree import DecisionTreeRegressor

from input_data import FLOAT_POINTER, SOURCE, NativeFeatures, build_library, iter_subject
from official_cohort import load_cohort

sys.path.insert(0, str(Path(__file__).resolve().parents[1]))
from pack_model import emit_model


def split_subjects(subjects, seed):
    subjects = sorted(set(subjects))
    if len(subjects) < 8:
        raise ValueError("Supply at least eight distinct PulseDB VitalDB subject files")
    order = np.random.default_rng(seed).permutation(subjects).tolist()
    size = max(2, round(len(order) * 0.2))
    return {"train": order[2 * size:], "validation": order[size:2 * size], "test": order[:size]}


def load_split(files, native, cap, eligible=None):
    features, pressure, subjects = [], [], []
    counts = Counter(selected=0, invalid_label=0, invalid_waveform=0, quality_rejected=0, accepted=0)
    for file in files:
        for window in iter_subject(file, cap, eligible[file.stem] if eligible is not None else None):
            counts["selected"] += 1
            sbp, dbp = window.pressure
            if not np.isfinite((sbp, dbp)).all() or not sbp > dbp > 0:
                counts["invalid_label"] += 1
                continue
            if window.waveform.shape != (1250,) or not np.isfinite(window.waveform).all():
                counts["invalid_waveform"] += 1
                continue
            values = native.from_125hz(window.waveform)
            if values is None:
                counts["quality_rejected"] += 1
                continue
            counts["accepted"] += 1
            features.append(values)
            pressure.append(window.pressure)
            subjects.append(window.subject)
    accepted_subjects = len(set(subjects))
    counts.update(subjects_supplied=len(files), subjects_accepted=accepted_subjects)
    return np.asarray(features), np.asarray(pressure), np.asarray(subjects), dict(counts)


def subject_means(values, subjects):
    return np.asarray([values[subjects == s].mean(axis=0) for s in np.unique(subjects)])


def paired_mae_difference(truth, candidate, baseline, subjects, seed):
    difference = subject_means(np.abs(candidate - truth) - np.abs(baseline - truth), subjects)
    samples = 5000
    rng = np.random.default_rng(seed)
    indices = rng.integers(len(difference), size=(samples, len(difference)))
    means = difference[indices].mean(axis=1)
    return {
        "candidate_minus_baseline_mmhg": difference.mean(axis=0).tolist(),
        "ci95_mmhg": np.quantile(means, [0.025, 0.975], axis=0).T.tolist(),
        "bootstrap_samples": samples,
    }


def evaluate(truth, predictions, subjects):
    error = predictions - truth
    absolute = np.abs(error)
    macro = subject_means(absolute, subjects).mean(axis=0)
    return {
        "subject_macro_mae": macro.tolist(),
        "mae": absolute.mean(axis=0).tolist(),
        "rmse": np.sqrt((error ** 2).mean(axis=0)).tolist(),
        "bias": error.mean(axis=0).tolist(),
        "error_sd": error.std(axis=0, ddof=1).tolist(),
    }


def make_artifact(model, scaler):
    artifact = {"schema": 1, "dataset": "PulseDB"}
    if isinstance(model, Ridge):
        slopes = model.coef_ / scaler.scale_
        intercepts = model.intercept_ - slopes @ scaler.mean_
        return dict(artifact, kind="ridge",
                    coefficients=np.column_stack((intercepts, slopes)).tolist())
    nodes, roots = [], []
    estimators = model.estimators_ if isinstance(model, RandomForestRegressor) else [model]
    for estimator in estimators:
        tree = estimator.tree_
        offset = len(nodes)
        roots.append(offset)
        for index, feature in enumerate(tree.feature):
            if feature < 0:
                sbp, dbp = tree.value[index, :, 0]
                nodes.append({"feature": -1, "sbp": float(sbp), "dbp": float(dbp)})
            else:
                threshold = float(tree.threshold[index])
                native = np.float32(threshold)
                # Preserve sklearn's <= comparison for every possible float32 input.
                if float(native) > threshold:
                    native = np.nextafter(native, np.float32(-np.inf))
                nodes.append({"feature": int(feature), "threshold": float(native),
                              "left": offset + int(tree.children_left[index]),
                              "right": offset + int(tree.children_right[index])})
    return dict(artifact, kind="forest", nodes=nodes, roots=roots)


def verify_parity(directory, header, features, expected):
    directory.mkdir()
    engine = directory / "ppg_model.c"
    shutil.copyfile(SOURCE / engine.name, engine)
    (directory / "ppg_trained_model.h").write_text(header, encoding="utf-8")
    library = build_library(directory, [engine])
    predict = library.ppg_model_predict
    predict.argtypes = [ctypes.c_void_p, FLOAT_POINTER, FLOAT_POINTER, FLOAT_POINTER]
    predict.restype = ctypes.c_bool
    model = ctypes.c_byte.in_dll(library, "ppg_frozen_model")
    results = []
    for row in features:
        sbp, dbp = ctypes.c_float(), ctypes.c_float()
        if not predict(ctypes.byref(model), row.ctypes.data_as(FLOAT_POINTER),
                       ctypes.byref(sbp), ctypes.byref(dbp)):
            raise ValueError("The C runtime rejected a held-out model prediction")
        results.append((sbp.value, dbp.value))
    maximum = float(np.max(np.abs(np.asarray(results) - expected)))
    if maximum > 0.1:
        raise ValueError(f"Python and C differed by up to {maximum:.4f} mmHg")
    return {"windows": len(features), "max_abs_difference_mmhg": maximum, "tolerance_mmhg": 0.1}


def run(data, output, cap, seed, cohort_path=None):
    if output.exists():
        raise ValueError("Choose a new output directory for this run")
    if not data.is_dir():
        raise ValueError(f"Subject directory does not exist: {data}")
    files = {p.stem: p for p in sorted(data.glob("*.mat")) if re.fullmatch(r"p\d{6}", p.stem)}
    cohort = load_cohort(cohort_path) if cohort_path is not None else None
    if cohort is None:
        partitions = split_subjects(files, seed)
    else:
        partitions = {name: list(subjects) for name, subjects in cohort["splits"].items()}
        required = set().union(*partitions.values())
        missing = sorted(required - files.keys())
        if missing:
            raise ValueError(f"Missing {len(missing)} planned PulseDB files: {', '.join(missing)}")
        files = {subject: files[subject] for subject in sorted(required)}
    with tempfile.TemporaryDirectory() as work:
        work = Path(work)
        native = NativeFeatures(work)
        splits = {
            name: load_split([files[s] for s in subjects], native, cap,
                             cohort["splits"][name] if cohort is not None else None)
            for name, subjects in partitions.items()
        }
        for name, (*_, coverage) in splits.items():
            if coverage["subjects_accepted"] < 2:
                raise ValueError(f"Fewer than two subjects passed feature extraction in {name}: {coverage}")
        x, y, subjects, _ = splits["train"]
        validation_x, validation_y, validation_subjects, _ = splits["validation"]
        test_x, test_y, test_subjects, _ = splits["test"]
        counts = Counter(subjects)
        weights = np.asarray([1 / counts[s] for s in subjects])
        weights /= weights.mean()
        scaler = StandardScaler().fit(x, sample_weight=weights)
        models = {
            "training_mean": DummyRegressor(strategy="mean"),
            "ridge": Ridge(alpha=1.0),
            "tree": DecisionTreeRegressor(max_depth=3, min_samples_leaf=8, random_state=seed),
            "forest": RandomForestRegressor(n_estimators=24, max_depth=5, min_samples_leaf=8,
                                            n_jobs=1, random_state=seed),
        }

        def predict(name, values):
            return models[name].predict(scaler.transform(values) if name == "ridge" else values)

        validation = {}
        for name, model in models.items():
            model.fit(scaler.transform(x) if name == "ridge" else x, y, sample_weight=weights)
            validation[name] = evaluate(validation_y, predict(name, validation_x), validation_subjects)

        def score(name):
            return np.mean(validation[name]["subject_macro_mae"])

        winner = min(("ridge", "tree", "forest"), key=score)
        test_predictions = predict(winner, test_x)
        baseline_predictions = predict("training_mean", test_x)
        artifact = make_artifact(models[winner], scaler)
        header = emit_model(artifact)
        parity = verify_parity(work / "parity", header, test_x, test_predictions)
        report = {
            "source": "PulseDB v1_0 VitalDB", "seed": seed, "windows_per_subject": cap,
            "pressure_order": ["SBP", "DBP"], "pressure_unit": "mmHg",
            "subjects": partitions, "coverage": {name: split[3] for name, split in splits.items()},
            "inputs_sha256": {},
            "validation": validation, "validation_best_candidate": winner,
            "candidate_beats_baseline_on_validation": bool(score(winner) < score("training_mean")),
            "test": {
                "training_mean": evaluate(test_y, baseline_predictions, test_subjects),
                winner: evaluate(test_y, test_predictions, test_subjects),
            },
            "paired_test_comparison": paired_mae_difference(
                test_y, test_predictions, baseline_predictions, test_subjects, seed),
            "parity": parity,
        }
        if cohort is not None:
            report["cohort"] = {key: value for key, value in cohort.items() if key != "splits"}
            report["cohort"]["manifest_sha256"] = hashlib.sha256(cohort_path.read_bytes()).hexdigest()
            for name, subjects in cohort["splits"].items():
                report["coverage"][name]["indexed_windows"] = sum(map(len, subjects.values()))
        for subject, path in files.items():
            with path.open("rb") as source:
                report["inputs_sha256"][subject] = hashlib.file_digest(source, "sha256").hexdigest()
        output.parent.mkdir(parents=True, exist_ok=True)
        # Prepare all outputs before publishing the new run directory.
        with tempfile.TemporaryDirectory(dir=output.parent) as staging:
            stage = Path(staging) / "run"
            stage.mkdir()
            for filename, value in (("report.json", report), ("candidate.json", artifact)):
                (stage / filename).write_text(json.dumps(value, indent=2, allow_nan=False) + "\n", encoding="utf-8")
            (stage / "ppg_trained_model.h").write_text(header, encoding="utf-8")
            stage.rename(output)
        return report


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("subjects", type=Path, help="Folder containing only v1_0 PulseDB_Vital subjects")
    parser.add_argument("output", type=Path, help="New directory for the report and experimental candidate")
    parser.add_argument("--windows-per-subject", type=int, default=80)
    parser.add_argument("--seed", type=int, default=1090854)
    parser.add_argument("--cohort", type=Path, help="Frozen official calibration-free sample manifest")
    args = parser.parse_args()
    if args.output.exists():
        parser.error("Choose a new output directory for this run")
    if args.windows_per_subject < 1:
        parser.error("--windows-per-subject must be positive")
    try:
        report = run(args.subjects, args.output, args.windows_per_subject, args.seed, args.cohort)
    except (ValueError, OSError, KeyError) as error:
        parser.exit(1, f"{error}\n")
    print(json.dumps({name: report[name] for name in ("coverage", "validation_best_candidate",
                                                      "test", "paired_test_comparison", "parity")}, indent=2))


if __name__ == "__main__":
    main()
