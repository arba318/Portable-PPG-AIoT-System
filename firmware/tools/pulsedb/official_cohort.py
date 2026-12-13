"""Freeze a subject-disjoint sample using the PulseDB v1_0 VitalDB indexes."""

import argparse
from collections import defaultdict
import hashlib
import json
from pathlib import Path
import re

import h5py
import numpy as np

SOURCE = "PulseDB v1_0 VitalDB official indexes"
SUBJECT = re.compile(r"p\d{6}")
SPLITS = ("train", "validation", "test")


def read_index(path, subset, excluded, sizes, rng):
    with h5py.File(path, "r") as file:
        group = file[f"VitalDB_{subset}_Subset"]
        names = group["Subj_Name"][()].ravel()
        segments = group["Subj_SegIDX"][()].ravel()
        if names.size != segments.size or not names.size:
            raise ValueError(f"Inconsistent subject and segment columns in {path.name}")
        rows = defaultdict(list)
        for i, reference in enumerate(names):
            tagged = "".join(map(chr, file[reference][()].ravel()))
            if not re.fullmatch(r"p\d{6}_1", tagged):
                raise ValueError(f"Expected a VitalDB source tag in {path.name}: {tagged}")
            rows[tagged[:7]].append(i)
        pool = sorted(set(rows) - excluded)
        if len(pool) < sum(sizes):
            raise ValueError(f"{path.name} contains only {len(pool)} eligible subjects")
        subjects = rng.permutation(pool).tolist()[:sum(sizes)]
        selected = {}
        for subject in subjects:
            indices = []
            for i in rows[subject]:
                value = float(file[segments[i]][()].item())
                if not value.is_integer() or value < 1:
                    raise ValueError(f"Invalid one-based MATLAB segment index in {path.name}")
                indices.append(int(value) - 1)
            if len(set(indices)) != len(indices):
                raise ValueError(f"Duplicate segment index for {subject} in {path.name}")
            selected[subject] = sorted(indices)
    return set(rows), selected


def freeze_cohort(info, excluded, train_count, validation_count, test_count, seed):
    if min(train_count, validation_count, test_count) < 2:
        raise ValueError("Choose at least two subjects per split")
    train_path = info / "VitalDB_Train_Info.mat"
    test_path = info / "VitalDB_CalFree_Test_Info.mat"
    rng = np.random.default_rng(seed)
    train_ids, development = read_index(train_path, "Train", excluded, (train_count, validation_count), rng)
    test_ids, test = read_index(test_path, "CalFree_Test", excluded, (test_count,), rng)
    if train_ids & test_ids:
        raise ValueError("The supplied author indexes overlap by subject")
    hashes = {}
    for path in (train_path, test_path):
        with path.open("rb") as file:
            hashes[path.name] = hashlib.file_digest(file, "sha256").hexdigest()
    development = list(development.items())
    return {
        "source": SOURCE,
        "seed": seed,
        "official_indexes_sha256": hashes,
        "official_subject_counts": {"train": len(train_ids), "test": len(test_ids)},
        "excluded_subjects": sorted(excluded),
        "splits": {"train": dict(development[:train_count]), "validation": dict(development[train_count:]),
                   "test": test},
    }


def load_cohort(path):
    cohort = json.loads(path.read_text())
    if cohort.get("source") != SOURCE or set(cohort.get("splits", {})) != set(SPLITS):
        raise ValueError("Expected a cohort generated from the official VitalDB indexes")
    assigned = set(cohort["excluded_subjects"])
    for name in SPLITS:
        subjects = cohort["splits"][name]
        if len(subjects) < 2:
            raise ValueError(f"The cohort must include at least two {name} subjects")
        for subject, indices in subjects.items():
            if not SUBJECT.fullmatch(subject) or subject in assigned:
                raise ValueError(f"Invalid, repeated, or excluded subject: {subject}")
            if (not indices or any(type(i) is not int or i < 0 for i in indices)
                    or indices != sorted(set(indices))):
                raise ValueError(f"Invalid segment list for {subject}")
            assigned.add(subject)
    return cohort


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("info", type=Path, help="Directory containing both official VitalDB Info MAT files")
    parser.add_argument("output", type=Path, help="New JSON manifest path")
    parser.add_argument("--exclude-pilot-report", type=Path)
    parser.add_argument("--train", type=int, default=48)
    parser.add_argument("--validation", type=int, default=12)
    parser.add_argument("--test", type=int, default=24)
    parser.add_argument("--seed", type=int, default=1090854)
    args = parser.parse_args()
    try:
        if args.output.exists():
            raise ValueError("Choose a new cohort manifest path")
        excluded = set()
        if args.exclude_pilot_report:
            prior = json.loads(args.exclude_pilot_report.read_text())
            excluded = set().union(*prior["subjects"].values())
        cohort = freeze_cohort(args.info, excluded, args.train, args.validation, args.test, args.seed)
        with args.output.open("x") as file:
            json.dump(cohort, file, indent=2)
            file.write("\n")
    except (OSError, ValueError, KeyError) as error:
        parser.exit(1, f"{error}\n")


if __name__ == "__main__":
    main()
