# Editor tools dependencies

The build uses repository-local sources with no runtime download.

| Component | Pinned upstream | Purpose | License |
| --- | --- | --- | --- |
| cmark-gfm | github/cmark-gfm 0.29.0.gfm.13 | CommonMark, GFM tables/tasks/autolinks, footnotes | BSD 2-Clause; see cmark-gfm/COPYING |
| pugixml | zeux/pugixml v1.14 | XML tree parsing | MIT; see pugixml/LICENSE.md |
| PicoSHA2 | okdshin/PicoSHA2 27fcf6979298949e8a462e16d09a0351c18fcaf2 | SHA-256 | MIT; see picosha2/LICENSE |
| Lua | lua.org 5.4.8 | Explicitly invoked document script plugins | MIT; see lua/LICENSE.txt |
| QuickJS-ng | quickjs-ng/quickjs v0.11.0 | Embedded JavaScript formatter and math renderer, without host I/O | MIT; see quickjs/LICENSE |
| Prettier | prettier 2.8.8 standalone + Babel parser | AST-based JavaScript/JSX formatting | MIT; see document-js/Prettier-LICENSE |
| MathJax | mathjax-full 3.2.2 | Offline TeX to SVG paths using LiteAdaptor | Apache 2.0; see document-js/MathJax-LICENSE |
| hash-library | stbrumme/hash-library d389d18112bcf7e4786ec5e8723f3658a7f433d7 | MD5, SHA-1, SHA3-256, CRC32 | zlib; see hash-library/LICENSE |

`tools/vendor-editor-tools.py` reproduces the source download from these pinned
upstream locations. It is a maintainer utility and is not run by CMake.
Dependency licenses are copied into the application's `licenses` directory.
Lua's official source archive SHA-256 is
`4f18ddae154e793e46eeab727c59ef1c0c0c2b744e7b94219710d76f530629ae`.
The runtime provides the base/table/string/math/utf8 libraries with the
document API. File, process, network, dynamic loading, debug, coroutine,
protected-call and native pattern-matching interfaces are unavailable.

`tools/bundle-document-tools.cjs` rebuilds the checked-in JavaScript bundles with
Prettier 2.8.8, mathjax-full 3.2.2 and esbuild 0.25.12. These are maintainer
dependencies only; CMake and the installed app require no Node/npm or network.
QuickJS's libc and host bindings are not linked. Memory is limited to 128 MiB,
the parser stack to 2 MiB, and each invocation to five seconds. MathJax's HTML,
autoload and require TeX packages are disabled; glyphs are self-contained paths.

Local source adjustments: cmark-gfm's CMake minimum is raised to 3.5 for CMake 4;
the hash sources use `portable_endian.h` for macOS and copy input blocks with
`memcpy` to avoid alignment/aliasing violations. The CRC32 eight-byte loop also
uses byte pointers and `memcpy`. Original license notices remain intact.
