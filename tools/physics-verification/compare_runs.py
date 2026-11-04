"""Compare complete BallanceTAS observations without float tolerances."""
import argparse
import json
import math
from pathlib import Path
import struct


def read_trace(path):
    frames = []
    for line_number, line in enumerate(Path(path).read_text(encoding="utf-8-sig").splitlines(), 1):
        if not line.strip() or line.startswith("#") or line.lstrip().startswith("EVENT:"):
            continue
        fields = [part.strip() for part in line.split("|")]
        if len(fields) != 7:
            raise ValueError(f"{path}:{line_number}: expected all seven physics columns")
        values = {"delta_time": fields[1], "speed": fields[5]}
        for column, name in ((3, "position"), (4, "velocity"), (6, "angular_velocity")):
            vector = fields[column].removeprefix("(").removesuffix(")").split(",")
            if len(vector) != 3:
                raise ValueError(f"{path}:{line_number}: malformed {name}")
            values.update({f"{name}.{axis}": value.strip() for axis, value in zip("xyz", vector)})
        bits = {}
        for name, value in values.items():
            number = float(value)
            if not math.isfinite(number):
                raise ValueError(f"{path}:{line_number}: nonfinite {name}")
            bits[name] = struct.pack("<f", number).hex()
        index = int(fields[0])
        if index != len(frames):
            raise ValueError(f"{path}:{line_number}: expected frame {len(frames)}, got {index}")
        frames.append({"frame": index, "input": fields[2], "values": values, "bits": bits})
    if not frames:
        raise ValueError(f"{path}: empty physics trace")
    return frames


def compare(reference_path, candidate_path):
    reference_path, candidate_path = Path(reference_path), Path(candidate_path)
    reference = json.loads(reference_path.read_text(encoding="utf-8-sig"))
    candidate = json.loads(candidate_path.read_text(encoding="utf-8-sig"))
    failures = []
    for label, result in (("reference", reference), ("candidate", candidate)):
        if not result.get("finished"):
            failures.append(f"{label} did not finish: {result.get('reason', '')}")
        elif not result.get("ok"):
            failures.append(f"{label} validation failed: {result.get('reason', '')}")
        if result.get("validation_start_frame") != 0:
            failures.append(f"{label} validation did not start at frame zero")
        if not any(event.get("name") == "level_finish" for event in result.get("events", [])):
            failures.append(f"{label} has no level_finish event")
    for field in ("finish_frame", "events", "record_sha256"):
        if reference.get(field) != candidate.get(field):
            failures.append(f"{field} differs")
    expected = read_trace(reference_path.parent / "trace.txt")
    actual = read_trace(candidate_path.parent / "trace.txt")
    for label, result, frames in (("reference", reference, expected), ("candidate", candidate, actual)):
        if result.get("live_frames") != len(frames):
            failures.append(f"{label} trace does not contain all captured frames")
    if len(expected) != len(actual):
        failures.append("trace lengths differ")
    first_difference = None
    divergent_frames = 0
    for ordinal, (left, right) in enumerate(zip(expected, actual)):
        changes = []
        for field in ("frame", "input"):
            if left[field] != right[field]:
                changes.append({"field": field, "reference": left[field], "candidate": right[field]})
        for field, bits in left["bits"].items():
            if bits != right["bits"][field]:
                changes.append({"field": field, "reference": left["values"][field],
                                "candidate": right["values"][field], "reference_bits": bits,
                                "candidate_bits": right["bits"][field]})
        if changes:
            divergent_frames += 1
            if first_difference is None:
                first_difference = {"ordinal": ordinal, "trace_frame": left["frame"], "changes": changes}
    report = {"identical": not failures and divergent_frames == 0,
              "reference_finished": bool(reference.get("finished")),
              "candidate_finished": bool(candidate.get("finished")),
              "reference_frames": len(expected), "candidate_frames": len(actual),
              "compared_frames": min(len(expected), len(actual)),
              "divergent_frames": divergent_frames, "first_difference": first_difference,
              "failures": failures}
    return report


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("reference", type=Path)
    parser.add_argument("candidate", type=Path)
    parser.add_argument("--output", type=Path)
    args = parser.parse_args()
    try:
        report = compare(args.reference, args.candidate)
    except (OSError, ValueError, OverflowError, struct.error) as error:
        report = {"identical": False, "failures": [str(error)]}
    text = json.dumps(report, indent=2, ensure_ascii=False)
    if args.output:
        args.output.write_text(text + "\n", encoding="utf-8")
    print(text)
    return 0 if report["identical"] else 1


if __name__ == "__main__":
    raise SystemExit(main())
