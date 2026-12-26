#!/usr/bin/env python3
"""Import menu hierarchy and Simplified Chinese labels from a fixed Npp tree."""
import argparse
import ast
import json
import re
import xml.etree.ElementTree as ET
from pathlib import Path


def main():
    parser = argparse.ArgumentParser()
    parser.add_argument("reference", type=Path, help="Notepad++ PowerEditor directory")
    parser.add_argument("output", type=Path)
    args = parser.parse_args()
    source = args.reference / "src"
    definitions, values = {}, {}
    for filename in ("menuCmdID.h", "resource.h"):
        for line in (source / filename).read_text().splitlines():
            match = re.match(r"\s*#define\s+(\w+)\s+(.+)", line)
            if match:
                definitions[match[1]] = match[2].split("//")[0].strip()

    def evaluate(name):
        if name not in values:
            def expression(node):
                if isinstance(node, ast.Constant) and isinstance(node.value, int):
                    return node.value
                if isinstance(node, ast.Name):
                    return evaluate(node.id)
                if isinstance(node, ast.BinOp) and isinstance(node.op, ast.Add):
                    return expression(node.left) + expression(node.right)
                if isinstance(node, ast.BinOp) and isinstance(node.op, ast.Sub):
                    return expression(node.left) - expression(node.right)
                raise ValueError(f"Unsupported menu constant {name}")
            values[name] = expression(ast.parse(definitions[name], mode="eval").body)
        return values[name]

    root = {"children": []}
    stack, pending, active = [], root, False
    for line in (source / "Notepad_plus.rc").read_text().splitlines():
        if line.strip() == "IDR_M30_MENU MENU":
            active = True
            continue
        if not active:
            continue
        popup = re.match(r'\s*POPUP\s+"((?:[^"\\]|\\.)*)"', line)
        item = re.match(r'\s*MENUITEM\s+"((?:[^"\\]|\\.)*)"\s*,\s*(IDM_\w+)', line)
        if popup:
            pending = {"label": popup[1], "command": -1, "key": "", "children": []}
            stack[-1]["children"].append(pending)
        elif line.strip() == "BEGIN":
            stack.append(pending)
        elif line.strip() == "END":
            stack.pop()
            if not stack:
                break
        elif re.match(r"\s*MENUITEM\s+SEPARATOR", line):
            stack[-1]["children"].append({"label": "", "command": 0, "key": ""})
        elif item:
            stack[-1]["children"].append({"label": item[1], "command": evaluate(item[2]), "key": ""})

    # The resource contains flat and alphabetically grouped language menus.
    # Runtime keeps one, and localization positions target the grouped variant.
    root["children"] = [node for n, node in enumerate(root["children"])
                        if node["command"] == -1 and node["label"] != "▼"
                        and not (node["label"] == "&Language" and
                                 any(other["label"] == "&Language" for other in root["children"][n+1:]))]
    chinese = ET.parse(args.reference / "installer/nativeLang/chineseSimplified.xml").getroot()
    main_menu = chinese.find("Native-Langue/Menu/Main")
    names = {}
    for section, attribute in (("Entries", "menuId"), ("SubEntries", "subMenuId"), ("Commands", "id")):
        for item in main_menu.find(section):
            names[item.attrib[attribute]] = item.attrib["name"]

    positions = re.findall(r'\{\s*(\d+),\s*(-?\d+),\s*(-?\d+),\s*"([^"]+)"\s*\}',
                           (source / "localization.cpp").read_text())
    for top, sub, nested, key in positions:
        node = root["children"][int(top)]
        for index in (int(sub), int(nested)):
            if index >= 0:
                node = node["children"][index]
        # Recent files is inserted at runtime; don't rename a resource leaf.
        if node["command"] == -1:
            node["key"] = key
    # The upstream '?' popup has no localization entry. Give it an application
    # identity so it is not silently omitted with unsupported top-level menus.
    for node in root["children"]:
        if node["label"] == "&?":
            node["key"] = "help"

    lines = ["// Generated from Notepad++ fd2f5c27839e943518b5a53325ffd5e95bb3e0d9.",
             "// tools/import_npp_menu_layout.py; depth, original command (-1 popup), label, language key."]

    def emit(nodes, depth):
        for node in nodes:
            command, key = node["command"], node["key"]
            if command == 48006:  # Theme import was retired.
                continue
            label = names.get(key if command == -1 else str(command), node["label"])
            if command == 47000:
                label = label.replace("Notepad++", "NotepadSharp")
            lines.append("{" + f"{depth},{command}," + json.dumps(label, ensure_ascii=False) +
                         "," + json.dumps(key) + "},")
            if command == -1:
                emit(node["children"], depth+1)

    emit(root["children"], 0)
    args.output.write_text("\n".join(lines) + "\n")
    print(f"Imported {len(lines)-2} menu records to {args.output}")


if __name__ == "__main__":
    main()
