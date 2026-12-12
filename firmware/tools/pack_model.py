"""Convert a fitted PulseDB model artifact into the firmware's C header."""

import argparse
import json
import math
from pathlib import Path
import struct


def float_literal(value):
    if type(value) not in (int, float) or not math.isfinite(value):
        raise ValueError("Model coefficients and thresholds must be finite numbers")
    try:
        native = struct.unpack("f", struct.pack("f", value))[0]
    except OverflowError as exc:
        raise ValueError("Value exceeds the model's float32 range") from exc
    if not math.isfinite(native):
        raise ValueError("Value exceeds the model's float32 range")
    literal = format(native, ".9g")
    return literal + ("" if "." in literal or "e" in literal else ".0") + "f"


def integer(value, low, high):
    if type(value) is not int or not low <= value <= high:
        raise ValueError("Tree index or feature is out of range")
    return value


def emit_model(artifact):
    if artifact.get("schema") != 1 or artifact.get("dataset") != "PulseDB":
        raise ValueError("Expected schema 1 with a fitted PulseDB artifact")
    if artifact.get("kind") == "ridge":
        rows = artifact["coefficients"]
        if len(rows) != 2 or any(len(row) != 7 for row in rows):
            raise ValueError("Expected two rows of intercept plus six coefficients")
        values = ",\n        ".join("{" + ", ".join(map(float_literal, row)) + "}" for row in rows)
        return (
            "const ppg_model_t ppg_frozen_model = {\n"
            "    .schema = PPG_MODEL_SCHEMA, .kind = PPG_MODEL_RIDGE,\n"
            f"    .ridge = {{\n        {values}\n    }},\n"
            "};\n"
        )
    if artifact.get("kind") != "forest":
        raise ValueError("Expected ridge or forest; use a single root for a decision tree")
    nodes, roots = artifact["nodes"], artifact["roots"]
    if not 1 <= len(nodes) <= 4096 or not 1 <= len(roots) <= 64:
        raise ValueError("Forest exceeds the firmware node or tree budget")
    limit = len(nodes) - 1
    roots = [integer(root, 0, limit) for root in roots]
    lines, children = [], []
    for node in nodes:
        feature = integer(node["feature"], -1, 5)
        if feature == -1:
            lines.append(f"    {{.feature = -1, .sbp = {float_literal(node['sbp'])}, .dbp = {float_literal(node['dbp'])}}},")
            children.append(())
        else:
            left, right = (integer(node[key], 0, limit) for key in ("left", "right"))
            lines.append(f"    {{.feature = {feature}, .left = {left}, .right = {right}, .threshold = {float_literal(node['threshold'])}}},")
            children.append((left, right))

    def check_tree(index, parents):
        if index in parents or len(parents) > 16:
            raise ValueError("Trees must be acyclic and at most 16 levels deep")
        for child in children[index]:
            check_tree(child, parents | {index})

    for root in roots:
        check_tree(root, set())
    output = "static const ppg_tree_node_t ppg_model_nodes[] = {\n" + "\n".join(lines) + "\n};\n"
    output += "static const uint16_t ppg_model_roots[] = {" + ", ".join(map(str, roots)) + "};\n"
    output += (
        "const ppg_model_t ppg_frozen_model = {\n"
        "    .schema = PPG_MODEL_SCHEMA, .kind = PPG_MODEL_FOREST,\n"
        f"    .nodes = ppg_model_nodes, .node_count = {len(nodes)},\n"
        f"    .roots = ppg_model_roots, .tree_count = {len(roots)},\n"
        "};\n"
    )
    return output


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("model", type=Path)
    parser.add_argument("header", type=Path)
    args = parser.parse_args()
    try:
        artifact = json.loads(args.model.read_text(encoding="utf-8"))
        output = emit_model(artifact)
        with args.header.open("x", encoding="utf-8") as file:
            file.write("/* Generated from a fitted model artifact. */\n" + output)
    except (OSError, ValueError, TypeError, KeyError, AttributeError) as error:
        parser.exit(1, f"{error}\n")


if __name__ == "__main__":
    main()
