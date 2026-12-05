#!/usr/bin/env python3
"""Vendor the pinned Notepad++ function-list data after SHA-256 verification."""
import argparse
import base64
import hashlib
import json
from pathlib import Path
import shutil

REVISION = "fd2f5c27839e943518b5a53325ffd5e95bb3e0d9"


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("checkout", type=Path)
    parser.add_argument("manifest", type=Path)
    args = parser.parse_args()
    entries = json.loads(args.manifest.read_text()).get("files", [])
    source = args.checkout / "PowerEditor/installer/functionList"
    destination = Path(__file__).resolve().parents[1] / "third_party/notepadplusplus-functions"
    files = sorted(source.glob("*.xml")) + [args.checkout / "LICENSE"]
    verified = []
    for path in files:
        name = "/" + path.relative_to(args.checkout).as_posix()
        data = path.read_bytes()
        digest = base64.b64encode(hashlib.sha256(data).digest()).decode()
        if not any(item.get("name") == name and item.get("hash") == digest
                   and item.get("size") == len(data) for item in entries):
            raise ValueError(f"Unverified pinned source: {name}")
        verified.append((path, hashlib.sha256(data).hexdigest(), len(data)))
    destination.mkdir(parents=True, exist_ok=True)
    for path, _, _ in verified:
        shutil.copyfile(path, destination / path.name)
    (destination / "inventory.json").write_text(json.dumps({
        "revision": REVISION,
        "files": [{"name": path.name, "sha256": digest, "size": size}
                  for path, digest, size in verified]
    }, indent=2) + "\n")
    print(f"Verified and copied {len(verified)-1} XML files and LICENSE to {destination}")


if __name__ == "__main__":
    main()
