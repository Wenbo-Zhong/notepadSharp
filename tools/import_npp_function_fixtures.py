#!/usr/bin/env python3
"""Copy function-list inputs from the pinned Notepad++ checkout for offline tests."""
import argparse
import hashlib
import json
from pathlib import Path
import shutil

REVISION = "fd2f5c27839e943518b5a53325ffd5e95bb3e0d9"


def normalize(value):
    if isinstance(value, str):
        return value.replace("\r\n", "\n")
    if isinstance(value, list):
        return [normalize(item) for item in value]
    if isinstance(value, dict):
        return {key: normalize(item) for key, item in value.items()}
    return value


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("checkout", type=Path)
    args = parser.parse_args()
    source = args.checkout / "PowerEditor/Test/FunctionList"
    destination = Path(__file__).resolve().parents[1] / "tests/fixtures/npp-function-list"
    cases = []
    for expected_path in sorted(source.rglob("unitTest.expected.result")):
        relative = expected_path.parent.relative_to(source)
        input_path = next(path for path in expected_path.parent.iterdir() if path.name.lower() == "unittest")
        expected = normalize(json.loads(expected_path.read_text(encoding="utf-8-sig")))
        canonical = {"root": expected["root"]}
        if "leaves" in expected:
            canonical["leaves"] = expected["leaves"]
        if "nodes" in expected:
            canonical["nodes"] = [{"name": node["name"], "leaves": node["leaves"]} for node in expected["nodes"]]
        target = destination / relative
        target.mkdir(parents=True, exist_ok=True)
        shutil.copyfile(input_path, target / "input")
        (target / "expected.json").write_text(json.dumps(canonical, ensure_ascii=False, separators=(",", ":")),
                                              encoding="utf-8")
        cases.append({"case": relative.as_posix(),
                      "input_sha256": hashlib.sha256(input_path.read_bytes()).hexdigest(),
                      "upstream_expected_sha256": hashlib.sha256(expected_path.read_bytes()).hexdigest()})
    custom = args.checkout / "PowerEditor/installer/filesForTesting/regexGlobalTest.xml"
    shutil.copyfile(custom, destination / "udl-regexGlobalTest/parser.xml")
    shutil.copyfile(args.checkout / "LICENSE", destination / "LICENSE")
    (destination / "inventory.json").write_text(json.dumps({"revision": REVISION, "cases": cases}, indent=2) + "\n")
    print(f"Copied {len(cases)} pinned fixture pairs to {destination}")


if __name__ == "__main__":
    main()
