#!/usr/bin/env python3
"""Extract original English menu names from a verified Notepad++ source snapshot."""
import argparse
import ast
import json
import re
from pathlib import Path


def generate(reference):
    definitions = {}
    for line in (reference / "menuCmdID.h").read_text().splitlines():
        match = re.match(r"\s*#define\s+(\w+)\s+(.+)", line)
        if match:
            definitions[match[1]] = match[2].split("//")[0].strip()

    values = {}

    def evaluate(name):
        if name in values:
            return values[name]

        def expression(node):
            if isinstance(node, ast.Constant) and isinstance(node.value, int):
                return node.value
            if isinstance(node, ast.Name):
                return evaluate(node.id)
            if isinstance(node, ast.BinOp) and isinstance(node.op, ast.Add):
                return expression(node.left) + expression(node.right)
            if isinstance(node, ast.BinOp) and isinstance(node.op, ast.Sub):
                return expression(node.left) - expression(node.right)
            raise ValueError(f"Unsupported menu constant: {name}")

        values[name] = expression(ast.parse(definitions[name], mode="eval").body)
        return values[name]

    def label(value):
        return value.replace("&&", "\0").replace("&", "").replace("\0", "&").split(r"\t")[0].strip()

    stack, pending, entries = [], "", {}
    active = False
    for line in (reference / "Notepad_plus.rc").read_text().splitlines():
        if line.strip() == "IDR_M30_MENU MENU":
            active = True
            continue
        if not active:
            continue
        popup = re.match(r'\s*POPUP\s+"((?:[^"\\]|\\.)*)"', line)
        if popup:
            pending = label(popup[1])
        elif line.strip() == "BEGIN":
            stack.append(pending)
            pending = ""
        elif line.strip() == "END":
            stack.pop()
            if not stack:
                break
        else:
            item = re.match(r'\s*MENUITEM\s+"((?:[^"\\]|\\.)*)"\s*,\s*(IDM_\w+)', line)
            if item and len(stack) > 1:
                entries.setdefault((stack[1], label(item[1])), evaluate(item[2]))
    if len(entries) < 200:
        raise ValueError("Original main menu extraction is incomplete")
    return entries


def main():
    parser = argparse.ArgumentParser()
    parser.add_argument("reference", type=Path)
    parser.add_argument("output", type=Path)
    args = parser.parse_args()
    entries = generate(args.reference)
    lines = ["// Generated from Notepad++ fd2f5c27839e943518b5a53325ffd5e95bb3e0d9.",
             "// tools/generate-npp-menu.py; first recursive match wins, as in the original."]
    for (menu, item), command in entries.items():
        lines.append("{{" + json.dumps(menu, ensure_ascii=False) + "," +
                     json.dumps(item, ensure_ascii=False) + "}," + str(command) + "},")
    args.output.write_text("\n".join(lines) + "\n")
    print(f"Extracted {len(entries)} original menu names to {args.output}")


if __name__ == "__main__":
    main()
