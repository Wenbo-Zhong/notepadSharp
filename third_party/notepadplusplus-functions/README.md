# Notepad++ function-list resources

The XML files are unchanged copies of `PowerEditor/installer/functionList/`
from Notepad++ commit `fcaaca3cb333f3e0fb0188d44a2c371df2ef0bfb`:
https://github.com/notepad-plus-plus/notepad-plus-plus/tree/fcaaca3cb333f3e0fb0188d44a2c371df2ef0bfb/PowerEditor/installer/functionList

The original GPLv3 license and XML authorship notices are preserved. These are
parser configuration data. `tools/import_npp_function_list.py` checks each file
against the pinned source manifest before copying it; `inventory.json` records
SHA-256 hashes. Building and running require no network.

Languages with a bundled rule use it by default; user-imported XML takes
priority. The parser preserves the original comment ranges, scope-end behavior,
name/class extraction and export discovery order. Languages without a bundled
rule retain the local navigator.

The upstream `fortran77.xml` contains an unmatched parenthesis in `commentExpr`.
The source XML is kept byte-for-byte. NotepadSharp adds that closing parenthesis
only to the in-memory bundled rule in `src/BundledFunctions.cpp`. External
XML files are validated as supplied, including files named `fortran77.xml`.
`overrideMap.xml` is preserved as upstream
association documentation; automatic migration of arbitrary user override maps
is not implemented by this bundle.
