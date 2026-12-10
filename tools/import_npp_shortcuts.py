#!/usr/bin/env python3
"""Import shortcut order and editor defaults from the fixed Notepad++ source."""
import argparse
import ast
import json
import re
from pathlib import Path


def main():
    parser = argparse.ArgumentParser()
    parser.add_argument("reference", type=Path, help="Notepad++ PowerEditor directory")
    parser.add_argument("output", type=Path, help="UI source directory")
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
                raise ValueError(f"Unsupported shortcut constant {name}")
            values[name] = expression(ast.parse(definitions[name], mode="eval").body)
        return values[name]

    text = (source / "Parameters.cpp").read_text()
    text = re.sub(r"//[^\n]*|/\*.*?\*/", "", text, flags=re.S)
    menu = text.split("winKeyDefs[]", 1)[1].split("};", 1)[0]
    ids = [evaluate(name) for name in re.findall(r"\{\s*\w+\s*,\s*(\w+)\s*,", menu)]
    ids = list(dict.fromkeys(ids))
    prefix = "// Generated from Notepad++ fd2f5c27839e943518b5a53325ffd5e95bb3e0d9.\n"
    prefix += "// tools/import_npp_shortcuts.py; preserve upstream list order.\n"
    key_names = {
        "VK_NULL": "", "0": "", "VK_DELETE": "Delete", "VK_BACK": "Back", "VK_RETURN": "Return",
        "VK_TAB": "Tab", "VK_SPACE": "Space", "VK_ADD": "KP_Add", "VK_SUBTRACT": "KP_Subtract", "VK_DIVIDE": "KP_Divide",
        "VK_INSERT": "Insert", "VK_DOWN": "Down", "VK_UP": "Up", "VK_LEFT": "Left", "VK_RIGHT": "Right",
        "VK_HOME": "Home", "VK_END": "End", "VK_PRIOR": "PgUp", "VK_NEXT": "PgDn", "VK_ESCAPE": "Esc",
        "VK_OEM_4": "[", "VK_OEM_6": "]", "VK_OEM_2": "/", "VK_OEM_5": "\\",
    }
    def binding(ctrl, alt, shift, key):
        if key not in key_names:
            if re.fullmatch(r"VK_[A-Z0-9]", key):
                key_names[key] = key[-1]
            elif re.fullmatch(r"VK_F\d+", key):
                key_names[key] = key[3:]
            elif re.fullmatch(r"VK_NUMPAD\d", key):
                key_names[key] = "KP_" + key[-1]
            else:
                raise ValueError(f"Unsupported shortcut key {key}")
        modifiers = [name for name, enabled in (("Ctrl", ctrl), ("Alt", alt), ("Shift", shift))
                     if enabled == "true"]
        return "+".join(modifiers + [key_names[key]]) if key_names[key] else ""

    menu_keys = {command: [] for command in ids}
    for key, command, ctrl, alt, shift in re.findall(
            r"\{\s*(\w+)\s*,\s*(\w+)\s*,\s*(true|false)\s*,\s*(true|false)\s*,\s*(true|false)\s*,", menu):
        value = binding(ctrl, alt, shift, key)
        if value:
            menu_keys[evaluate(command)].append(value)
    args.output.joinpath("OriginalMenuShortcuts.inc").write_text(prefix + "\n".join(
        f"{{{command},{{{','.join(json.dumps(key) for key in keys)}}}}},"
        for command, keys in menu_keys.items()) + "\n")

    editor = text.split("scintKeyDefs[]", 1)[1].split("};", 1)[0]
    rows = re.findall(r'\{\s*L"([^"]*)"\s*,\s*(SCI_\w+)\s*,\s*(true|false)\s*,\s*'
                      r'(true|false)\s*,\s*(true|false)\s*,\s*(\w+)\s*,\s*(\w+)\s*\}', editor)
    commands = {}
    for label, message, ctrl, alt, shift, key, redirect in rows:
        value = binding(ctrl, alt, shift, key)
        command = commands.setdefault(message, [evaluate(redirect) if redirect != "0" else 0, label, []])
        if value:
            command[2].append(value)
    lines = []
    for message, (redirect, label, keys) in commands.items():
        encoded = ",".join(json.dumps(key) for key in keys)
        lines.append(f"{{{message},{redirect},{json.dumps(label)},{{{encoded}}}}},")
    args.output.joinpath("OriginalEditorShortcuts.inc").write_text(prefix + "\n".join(lines) + "\n")
    print(f"Imported {len(ids)} menu commands and {len(commands)} editor commands")


if __name__ == "__main__":
    main()
