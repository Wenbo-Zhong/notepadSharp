"""Import unchanged toolbar resources from the pinned Notepad++ checkout."""
from pathlib import Path
import argparse
import json
import re
import shutil

parser = argparse.ArgumentParser(description=__doc__)
parser.add_argument("checkout", type=Path)
args = parser.parse_args()
repository = Path(__file__).resolve().parents[1]
source = args.checkout / "PowerEditor/src"
destination = repository / "third_party/notepadplusplus-toolbar"
resources = dict(re.findall(r'^\s*(\w+)\s+(?:ICON|BITMAP)\s+"([^"]+)"',
                           (source / "Notepad_plus.rc").read_text(encoding="utf-8-sig"), re.M))
definitions = dict(re.findall(r'^\s*#define\s+(\w+)\s+([^\r\n/]+)',
                             (source / "menuCmdID.h").read_text(), re.M))

def command_id(name):
    if name.isdigit():
        return int(name)
    return sum(command_id(term.strip()) for term in
               definitions[name].strip().strip("()").strip().split("+"))

toolbar = (source / "Notepad_plus.cpp").read_text(encoding="utf-8-sig").split(
    "toolBarIcons[]{", 1)[1].split("};", 1)[0]
custom = re.findall(r'\{\s*L"([^"]+)",\s*(true|false)\s*\}',
                    (source / "WinControls/ToolBar/ToolBar.cpp").read_text())
rows, entries = [], []
ordinal = 0
for index, match in enumerate(re.finditer(r'\{([^{}]+)\}', toolbar)):
    fields = [field.strip() for field in match.group(1).split(",")]
    assert len(fields) == 10, (index, fields)
    row = {"index": index, "id": command_id(fields[0]), "symbol": fields[0]}
    if row["id"]:
        row["custom"], disabled = custom[ordinal]
        row["custom_disabled"] = disabled == "true"
        row["resources"] = [resources[field] for field in fields[1:]]
        for filename in row["resources"]:
            target = destination / filename
            target.parent.mkdir(parents=True, exist_ok=True)
            shutil.copyfile(source / filename, target)
        paths = ",".join(json.dumps(path) for path in row["resources"])
        entries.append(f'{{{row["id"]},"{row["custom"]}",{disabled},{{{paths}}}}},')
        ordinal += 1
    else:
        entries.append('{0,"",false,{}},')
    rows.append(row)
assert len(rows) == 41 and ordinal == 32
shutil.copyfile(args.checkout / "LICENSE", destination / "LICENSE")
(destination / "inventory.json").write_text(json.dumps(rows, indent=2) + "\n")
(destination / "ToolbarData.inc").write_text(
    "// Generated from the pinned original toolBarIcons and toolbarIconIDs arrays.\n" +
    "\n".join(entries) + "\n")
print(f"Imported {ordinal} actions and {len(rows)-ordinal} separators into {destination}")
