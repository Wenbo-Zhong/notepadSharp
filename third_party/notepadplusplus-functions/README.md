# Notepad++ function-list resources

The XML files are unchanged copies of `PowerEditor/installer/functionList/`
from Notepad++ commit `fd2f5c27839e943518b5a53325ffd5e95bb3e0d9`:
https://github.com/notepad-plus-plus/notepad-plus-plus/tree/fd2f5c27839e943518b5a53325ffd5e95bb3e0d9/PowerEditor/installer/functionList

The original GPLv3 license and XML authorship notices are preserved. These are
parser configuration data. `tools/import_npp_function_list.py` checks each file
against the pinned source manifest before copying it; `inventory.json` records
SHA-256 hashes. Building and running require no network.

Languages with a bundled rule use it by default; user-imported XML takes
priority. The parser preserves the original comment ranges, scope-end behavior,
name/class extraction and export discovery order. Languages without a bundled
rule retain the local navigator.

The upstream `fortran77.xml` contains an unmatched parenthesis in `commentExpr`.
It is kept byte-for-byte and explicitly reports the error, including when used
as the default. `overrideMap.xml` is preserved as upstream
association documentation; automatic migration of arbitrary user override maps
is not implemented by this bundle.
