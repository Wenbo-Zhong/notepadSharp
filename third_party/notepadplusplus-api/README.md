# Notepad++ default API resources

The 34 XML files in `autoCompletion/` are unchanged copies of
`PowerEditor/installer/APIs/*.xml` from Notepad++ commit
`fd2f5c27839e943518b5a53325ffd5e95bb3e0d9`:
https://github.com/notepad-plus-plus/notepad-plus-plus/tree/fd2f5c27839e943518b5a53325ffd5e95bb3e0d9/PowerEditor/installer/APIs

Copyright belongs to the original authors. The original repository's GPLv3
license is preserved in `LICENSE`; individual XML authorship notices remain
inside each file. These are editor completion data, not lexer implementations.

`cmake/BundledApis.cmake` embeds the XML in the shared core, split on line
boundaries for compiler portability. No network access is needed to build or
run. User-imported language APIs override these defaults.
