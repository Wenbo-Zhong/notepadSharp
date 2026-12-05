# Original Notepad++ function-list fixtures

Inputs and expected results originate from `PowerEditor/Test/FunctionList` at
Notepad++ commit `fd2f5c27839e943518b5a53325ffd5e95bb3e0d9`. Input bytes are unchanged.
Expected JSON only changes object-key order and normalizes CRLF in symbol names;
array order and all names remain authoritative. The GPLv3 license is retained.
`inventory.json` records the original input and expected-file hashes.
Run `tools/import_npp_function_fixtures.py <pinned-checkout>` to regenerate.

The Bash fixture expects `setenv`, but its declaration ends at the inverted
comment range's end. The pinned `functionParser.cpp:422–423` skips such a match.
The regression retains the upstream expectation and separately verifies this
documented source/fixture conflict; it does not count Bash as an exact fixture pass.
The pinned Fortran77 parser has an invalid comment regex and must report an error.
`udl-regexGlobalTest` explicitly loads its test-only rule, which is not a shipped
default language association.
