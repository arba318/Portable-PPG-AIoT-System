import os
from pathlib import Path
import subprocess
import sys
import tempfile

ROOT = Path(__file__).resolve().parents[1]
sys.path.insert(0, str(ROOT / "tools"))
from pack_model import emit_model


with tempfile.TemporaryDirectory() as folder:
    folder = Path(folder)
    src = folder / "check.c"
    src.write_text(
        '#include "ppg_model.h"\n#include "ppg_trained_model.h"\n'
        'int main(void) { return ppg_frozen_model.schema != PPG_MODEL_SCHEMA; }\n',
        encoding="utf-8",
    )
    ridge = {"schema": 1, "dataset": "PulseDB", "kind": "ridge", "coefficients": [[120] + [0] * 6, [80] + [0] * 6]}
    forest = {"schema": 1, "dataset": "PulseDB", "kind": "forest", "roots": [0],
              "nodes": [{"feature": 0, "threshold": 75, "left": 1, "right": 2},
                        {"feature": -1, "sbp": 115, "dbp": 77}, {"feature": -1, "sbp": 125, "dbp": 80}]}
    for model in (ridge, forest):
        (folder / "ppg_trained_model.h").write_text(emit_model(model), encoding="utf-8")
        subprocess.run([os.environ.get("CC", "cc"), "-std=c11", "-pedantic", "-Werror", "-I", str(ROOT / "src"),
                        str(src), "-o", str(folder / "check")], check=True)
        subprocess.run([str(folder / "check")], check=True)
    forest["nodes"][0]["left"] = 0
    try:
        emit_model(forest)
    except ValueError:
        pass
    else:
        raise AssertionError("Cyclic model should be rejected")
print("Model packer compiles ridge and tree fixtures and rejects a cycle.")
