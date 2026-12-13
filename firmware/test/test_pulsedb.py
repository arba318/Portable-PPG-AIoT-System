import json
from pathlib import Path
import sys
import tempfile
import unittest

import h5py
import numpy as np
from sklearn.ensemble import RandomForestRegressor
from sklearn.linear_model import Ridge
from sklearn.preprocessing import StandardScaler
from sklearn.tree import DecisionTreeRegressor

TOOLS = Path(__file__).resolve().parents[1] / "tools" / "pulsedb"
sys.path.insert(0, str(TOOLS))
from input_data import NativeFeatures, iter_subject, select_indices
from official_cohort import freeze_cohort, load_cohort
from train import emit_model, make_artifact, paired_mae_difference, run, split_subjects, verify_parity


class PulseDBTests(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        cls.temp = tempfile.TemporaryDirectory()
        cls.addClassCleanup(cls.temp.cleanup)
        cls.path = Path(cls.temp.name)
        cls.native = NativeFeatures(cls.path)

    def fixture(self, count, subject=42):
        path = self.path / f"p{subject:06d}.mat"
        t = np.arange(1250) / 125
        rate = 1.25 if subject == 42 else 1.0 + subject / 30
        with h5py.File(path, "w") as file:
            windows = file.create_group("Subj_Wins")
            refs = file.create_group("#refs#")
            values = {
                "PPG_Raw": (np.cos(2 * np.pi * rate * t) + 1) / 2,
                "SegSBP": np.array([124.5 if subject == 42 else 112.0 + subject]),
                "SegDBP": np.array([80.25 if subject == 42 else 70.0 + subject * 0.5]),
                "SubjectID": np.array([ord(letter) for letter in path.stem], dtype=np.uint16),
            }
            for field, value in values.items():
                target = refs.create_dataset(field, data=value.reshape(-1, 1))
                windows.create_dataset(field, shape=(count, 1), dtype=h5py.ref_dtype,
                                       data=np.full((count, 1), target.ref, dtype=h5py.ref_dtype))
        return path

    def test_reads_matlab_struct_and_shared_c_features(self):
        path = self.fixture(3)
        rows = list(iter_subject(path, 2))
        self.assertEqual([(row.subject, row.index) for row in rows], [("p000042", 0), ("p000042", 2)])
        self.assertEqual(rows[0].pressure, (124.5, 80.25))
        self.assertEqual(rows[0].waveform.shape, (1250,))
        features = self.native.from_125hz(rows[0].waveform)
        self.assertEqual(len(features), 6)
        self.assertAlmostEqual(features[0], 75, delta=0.5)
        self.assertIsNone(self.native.from_125hz(np.ones(1250)))
        self.assertIsNone(self.native.from_125hz(np.zeros(1249)))

    def test_subject_splits_are_disjoint_and_repeatable(self):
        ids = [f"p{i:06d}" for i in range(12)]
        split = split_subjects(ids, 1090854)
        self.assertEqual(split, split_subjects(ids[::-1], 1090854))
        self.assertEqual(set().union(*split.values()), set(ids))
        self.assertEqual(sum(map(len, split.values())), len(ids))
        self.assertEqual([len(group) for group in split.values()], [8, 2, 2])
        self.assertEqual(select_indices(9, 3), [0, 4, 8])

    def test_end_to_end_on_generated_subject_files(self):
        with tempfile.TemporaryDirectory(dir=self.path) as workspace:
            root = Path(workspace)
            data = root / "subjects"
            data.mkdir()
            paths = [self.fixture(9, subject) for subject in range(12)]
            for path in paths:
                path.rename(data / path.name)
            output = root / "result"
            report = run(data, output, 9, 1090854)
            self.assertEqual([c["accepted"] for c in report["coverage"].values()], [72, 18, 18])
            self.assertEqual(set(report["validation"]), {"training_mean", "ridge", "tree", "forest"})
            self.assertEqual(report["parity"]["windows"], 18)
            self.assertLess(report["parity"]["max_abs_difference_mmhg"], 0.1)
            self.assertEqual({p.name for p in output.iterdir()},
                             {"report.json", "candidate.json", "ppg_trained_model.h"})

    def test_official_cohort_preserves_window_indices_and_excludes_pilot(self):
        with tempfile.TemporaryDirectory(dir=self.path) as directory:
            root = Path(directory)
            for stem, subjects in (("Train", range(8)), ("CalFree_Test", range(20, 24))):
                with h5py.File(root / f"VitalDB_{stem}_Info.mat", "w") as file:
                    group = file.create_group(f"VitalDB_{stem}_Subset")
                    subjects = list(subjects)
                    names = group.create_dataset("Subj_Name", (1, len(subjects) * 2), dtype=h5py.ref_dtype)
                    indices = group.create_dataset("Subj_SegIDX", names.shape, dtype=h5py.ref_dtype)
                    refs = file.create_group("#refs#")
                    for index, subject in enumerate(subjects):
                        name = np.array([ord(x) for x in f"p{subject:06d}_1"], dtype=np.uint16)
                        names[0, index * 2:index * 2 + 2] = [refs.create_dataset(str(index), data=name).ref] * 2
                    for i in range(2):
                        ref = refs.create_dataset(f"index{i}", data=[3 + i * 3]).ref
                        indices[0, i::2] = [ref] * len(subjects)
            cohort = freeze_cohort(root, {"p000020"}, 4, 2, 3, 1090854)
            result = root / "cohort.json"
            result.write_text(json.dumps(cohort))
            loaded = load_cohort(result)
            self.assertEqual([len(x) for x in loaded["splits"].values()], [4, 2, 3])
            self.assertEqual(set(loaded["splits"]["test"]), {"p000021", "p000022", "p000023"})
            self.assertEqual(loaded["splits"]["test"]["p000022"], [2, 5])
            subject_file = self.fixture(8, 22)
            self.assertEqual([row.index for row in iter_subject(subject_file, 3, [2, 5])], [2, 5])
            data = root / "subjects"
            data.mkdir()
            for subjects in loaded["splits"].values():
                for subject in subjects:
                    path = self.fixture(8, int(subject[1:]))
                    path.rename(data / path.name)
            path = self.fixture(8, 20)
            path.rename(data / path.name)
            report = run(data, root / "run", 3, 1090854, result)
            self.assertEqual([c["selected"] for c in report["coverage"].values()], [8, 4, 6])
            self.assertNotIn("p000020", report["inputs_sha256"])
            self.assertEqual(report["parity"]["windows"], 6)
            cohort["splits"]["test"]["p000020"] = [0]
            result.write_text(json.dumps(cohort))
            with self.assertRaisesRegex(ValueError, "excluded subject"):
                load_cohort(result)

    def test_paired_bootstrap_weights_subjects_equally(self):
        truth = np.zeros((4, 2))
        candidate = np.array([[1, 1], [1, 1], [1, 1], [3, 3]])
        baseline = np.array([[0, 0], [0, 0], [0, 0], [2, 2]])
        result = paired_mae_difference(truth, candidate, baseline, np.array(["a", "a", "a", "b"]), 31)
        self.assertEqual(result["candidate_minus_baseline_mmhg"], [1, 1])
        self.assertEqual(result["ci95_mmhg"], [[1, 1], [1, 1]])

    def test_all_candidate_types_match_c_at_float32_inputs(self):
        rng = np.random.default_rng(7)
        features = rng.normal(size=(128, 6)).astype(np.float32)
        pressure = np.column_stack((120 + features[:, 0] * 8, 78 + features[:, 1] * 4))
        scaler = StandardScaler().fit(features)
        for model in (Ridge(), DecisionTreeRegressor(max_depth=3),
                      RandomForestRegressor(n_estimators=4, max_depth=3, random_state=7)):
            with self.subTest(model=type(model).__name__):
                inputs = scaler.transform(features) if isinstance(model, Ridge) else features
                model.fit(inputs, pressure)
                expected = model.predict(inputs)
                header = emit_model(make_artifact(model, scaler))
                result = verify_parity(self.path / type(model).__name__, header, features, expected)
                self.assertLess(result["max_abs_difference_mmhg"], 0.1)


if __name__ == "__main__":
    unittest.main()
