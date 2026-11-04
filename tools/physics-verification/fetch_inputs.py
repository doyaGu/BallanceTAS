"""Fetch pinned public recordings and verify cached input bytes."""

import argparse
import hashlib
import json
from pathlib import Path, PurePosixPath
import re
from urllib.parse import quote
from urllib.request import urlopen


def main():
    root = Path(__file__).resolve().parent
    manifest = json.loads((root / "corpus.json").read_text(encoding="utf-8"))
    commit = manifest["commit"]
    if not re.fullmatch(r"[0-9a-f]{40}", commit):
        raise ValueError("A full pinned Git commit is required")
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--output-dir", type=Path,
                        default=root.parents[1] / "build/verification/inputs")
    args = parser.parse_args()
    repository = manifest["repository"].removeprefix("https://github.com/")
    if not re.fullmatch(r"[\w.-]+/[\w.-]+", repository):
        raise ValueError("Invalid source repository")
    seen = set()
    for row in manifest["records"]:
        name, source, digest = row["file"], row["path"], row["sha256"]
        if (not re.fullmatch(r"(?:SR|HS)\d{2}_[0-9a-f]{12}\.tas", name)
                or name in seen or PurePosixPath(source).is_absolute()
                or ".." in PurePosixPath(source).parts or "\\" in source
                or not re.fullmatch(r"[0-9a-f]{64}", digest)):
            raise ValueError(f"Invalid or duplicate input: {name}")
        seen.add(name)
        target = args.output_dir / name
        if target.exists():
            data = target.read_bytes()
        else:
            url = f"https://raw.githubusercontent.com/{repository}/{commit}/" + quote(source, safe="/")
            with urlopen(url, timeout=30) as response:
                data = response.read()
        if hashlib.sha256(data).hexdigest() != digest:
            raise ValueError(f"Input hash mismatch: {name}")
        if not target.exists():
            target.parent.mkdir(parents=True, exist_ok=True)
            target.write_bytes(data)
    print(f"Verified {len(seen)} recordings in {args.output_dir}")


if __name__ == "__main__":
    main()
