"""Read PulseDB v1_0 subject windows and run the firmware feature extractor."""

import ctypes
from dataclasses import dataclass
import os
from pathlib import Path
import subprocess

import h5py
import numpy as np
from scipy.signal import resample_poly

SOURCE = Path(__file__).resolve().parents[2] / "src"
FIELDS = ("SubjectID", "SegSBP", "SegDBP", "PPG_Raw")
FLOAT_POINTER = ctypes.POINTER(ctypes.c_float)


@dataclass(frozen=True)
class Window:
    subject: str
    index: int
    pressure: tuple[float, float]
    waveform: np.ndarray


def select_indices(count, cap):
    if cap < 1:
        raise ValueError("The window cap must be positive")
    if count <= cap:
        return list(range(count))
    if cap == 1:
        return [count // 2]
    return [index * (count - 1) // (cap - 1) for index in range(cap)]


def iter_subject(path, cap, eligible_indices=None):
    with h5py.File(path, "r") as file:
        group = file["Subj_Wins"]
        fields = {name: group[name] for name in FIELDS}
        referenced = {
            name: h5py.check_dtype(ref=field.dtype) is not None
            for name, field in fields.items()
        }
        sizes = {fields[name].size for name in FIELDS if referenced[name]}
        if len(sizes) > 1 or (any(referenced.values()) and not all(referenced.values())):
            raise ValueError(f"{path.name} has inconsistent Subj_Wins fields")
        count = sizes.pop() if sizes else 1
        if count == 0:
            raise ValueError(f"{path.name} has no windows")
        refs = {name: fields[name][()].ravel() for name in FIELDS if referenced[name]}
        eligible = range(count) if eligible_indices is None else eligible_indices
        if eligible and (eligible[0] < 0 or eligible[-1] >= count):
            raise ValueError(f"{path.name} does not contain the indexed PulseDB windows")
        for position in select_indices(len(eligible), cap):
            index = eligible[position]
            arrays = {
                name: np.asarray(file[refs[name][index]][()] if name in refs else fields[name][()]).ravel()
                for name in FIELDS
            }
            subject = "".join(chr(int(code)) for code in arrays["SubjectID"]).rstrip("\x00")
            if subject != path.stem:
                raise ValueError(f"{path.name} has a mismatched subject ID at window {index}")
            pressure = tuple(
                float(arrays[name][0]) if arrays[name].size == 1 else float("nan")
                for name in ("SegSBP", "SegDBP")
            )
            yield Window(subject, index, pressure, arrays["PPG_Raw"])


def build_library(directory, sources):
    library = directory / "ppg.so"
    subprocess.run(
        [os.environ.get("CC", "cc"), "-std=c11", "-O2", "-shared", "-fPIC",
         "-I", str(SOURCE), *map(str, sources), "-lm", "-o", str(library)],
        check=True,
    )
    return ctypes.CDLL(str(library))


def resample_125hz(waveform):
    if waveform.shape != (1250,) or not np.isfinite(waveform).all():
        return None
    return np.ascontiguousarray(resample_poly(waveform.astype(np.float64), 4, 5, padtype="line"),
                                dtype=np.float32)


class NativeFeatures:
    def __init__(self, directory):
        self.extract = build_library(directory, [SOURCE / "ppg_model.c"]).ppg_features
        self.extract.argtypes = [FLOAT_POINTER, FLOAT_POINTER]
        self.extract.restype = ctypes.c_bool

    def from_125hz(self, waveform):
        signal = resample_125hz(waveform)
        if signal is None:
            return None
        values = np.empty(6, dtype=np.float32)
        if self.extract(signal.ctypes.data_as(FLOAT_POINTER), values.ctypes.data_as(FLOAT_POINTER)):
            return values
        return None
