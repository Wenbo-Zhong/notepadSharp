# Notepad++ toolbar resources

Unchanged ICO and BMP files from Notepad++ commit
`fd2f5c27839e943518b5a53325ffd5e95bb3e0d9`, under `PowerEditor/src/icons`:
https://github.com/notepad-plus-plus/notepad-plus-plus/tree/fd2f5c27839e943518b5a53325ffd5e95bb3e0d9/PowerEditor/src/icons

Copyright belongs to the original authors. The original GPLv3 license is
preserved in `LICENSE`. `inventory.json` and `ToolbarData.inc` preserve the
32 commands, 9 separators, icon order and custom icon names from
`Notepad_plus.cpp` and `WinControls/ToolBar/ToolBar.cpp`.

Regenerate with `python3 tools/import_npp_toolbar.py /path/to/pinned/checkout`.
`cmake/BundledToolbar.cmake` embeds these files for offline portable builds.
