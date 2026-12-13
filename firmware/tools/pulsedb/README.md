# PulseDB training and firmware export

This workflow trains an experimental cuffless blood-pressure estimator from scratch using the VitalDB-derived subject files in `PulseDB v1_0`. Use the individual `Segment_Files/PulseDB_Vital/pNNNNNN.mat` files from the authors' download links. The prepared benchmark subsets contain a different PPG field. Keep the data and generated artifacts local under the ignored `firmware/.pulsedb/` directory and follow the VitalDB-derived data license. [Wang et al. (2023)](https://doi.org/10.3389/fdgth.2022.1090854) · [PulseDB v1_0 downloads and license](https://github.com/pulselabteam/PulseDB/tree/v1_0) · [Dataset field guide](https://eceweb1.rutgers.edu/~laleh/files/PulseDB.pdf)

## Run locally

From the repository root with Python 3.11–3.14 and a C compiler available as `cc` or specified via `CC`:

```sh
python3 -m venv .venv-pulsedb
.venv-pulsedb/bin/python -m pip install -r firmware/tools/pulsedb/requirements.txt
.venv-pulsedb/bin/python -m unittest discover -s firmware/test -p test_pulsedb.py -v

.venv-pulsedb/bin/python firmware/tools/pulsedb/train.py \
  firmware/.pulsedb/v1_0/PulseDB_Vital \
  firmware/.pulsedb/pilot-v1 \
  --windows-per-subject 80
```

Supply at least eight distinct subjects. Each of the three splits must retain windows from at least two subjects after the firmware quality checks. Use a new output directory for each run.

## Method

1. Split subject files into train, validation, and test groups using the fixed seed. Sample up to 80 evenly spaced windows per subject by default.
2. Read `PPG_Raw` and the `SegSBP` and `SegDBP` labels. Resample each 10-second waveform from 125 Hz to 100 Hz and compute the six morphology features with the compiled firmware `ppg_features()`. Keep counts of invalid labels, invalid waveforms, and windows rejected by the firmware extractor.
3. Weight subjects equally during fitting. Compare a weighted training-mean baseline, ridge regression, a shallow decision tree, and a compact random forest on validation. Select the candidate with the lowest average of the subject-level SBP and DBP mean absolute errors. Evaluate that candidate and the baseline on held-out subjects.
4. Export the candidate in the existing firmware schema, compile it with the C evaluator, and require agreement with Python within 0.1 mmHg on held-out feature vectors. The run directory contains `report.json`, `candidate.json`, and the generated `ppg_trained_model.h`.

The report records split membership, input SHA-256 hashes, accepted-window coverage, model metrics, and the maximum absolute Python–C difference. The default pilot command uses its own subject split.

## Run a calibration-free sample using the authors’ indexes

Download `VitalDB_Train_Info.mat` and `VitalDB_CalFree_Test_Info.mat` into `firmware/.pulsedb/v1_0/Supplementary_Info_Files`, then freeze the cohort before fitting. With the default counts, the manifest selects 48 training and 12 validation subjects from the training index and 24 test subjects from the calibration-free index. The optional pilot report excludes every previously used subject. [PulseDB v1_0 supplementary file guide](https://github.com/pulselabteam/PulseDB/blob/v1_0/Supplementary_Info_Files/File_Preparation_Guide.md)

```sh
.venv-pulsedb/bin/python firmware/tools/pulsedb/official_cohort.py \
  firmware/.pulsedb/v1_0/Supplementary_Info_Files \
  firmware/.pulsedb/v1_0/official-cohort-84.json \
  --exclude-pilot-report firmware/.pulsedb/pilot-v1/report.json

.venv-pulsedb/bin/python firmware/tools/pulsedb/train.py \
  firmware/.pulsedb/v1_0/PulseDB_Vital \
  firmware/.pulsedb/calibration-free-84 \
  --cohort firmware/.pulsedb/v1_0/official-cohort-84.json \
  --windows-per-subject 80
```

The manifest lists the raw subject files required for the second command. The trainer checks every planned file is present and pulls only indexed segments before applying the cap. This benchmark uses an 84-subject sample, the project's morphology features, and compact models. The paper uses its own full cohort and model configuration. [Wang et al. (2023)](https://doi.org/10.3389/fdgth.2022.1090854)

The paired test comparison gives each subject equal weight. A negative difference means the candidate has lower mean absolute error than the training-mean baseline. The 95% bootstrap interval resamples held-out subjects and describes uncertainty on the sampled cohort.

### 84-subject run

The feature extractor accepted 6,574 of 6,720 sampled windows, including 1,879 windows from all 24 held-out subjects. Ridge had the lowest combined validation MAE among the three fitted models. On test, its subject-weighted SBP/DBP MAE was 15.68/9.37 mmHg. The training-mean baseline was 15.60/9.72 mmHg. The paired intervals crossed zero for both pressures. The generated header compiled for ESP32-S3, and Python and host C agreed within 0.000031 mmHg across the test windows. The candidate stays in the local run directory.

## Validation still needed

The Python–C check verifies that the exported model computes the same predictions. Pressure accuracy requires an adequately sized held-out cohort and a separate evaluation with recordings from the ESP32-S3 and MAX30102 against a reference. PulseDB uses previously recorded clinical PPG, so transfer to the project's sensor and placement must be measured. Keep pilot outputs in the run directory while that work is pending. [Wang et al. (2023)](https://doi.org/10.3389/fdgth.2022.1090854)
