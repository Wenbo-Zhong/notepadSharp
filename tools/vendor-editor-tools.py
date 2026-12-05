"""Fetch pinned, offline-build dependencies from their upstream repositories."""
import io
import hashlib
import tarfile
import urllib.request
from pathlib import Path

root = Path(__file__).resolve().parents[1] / "third_party"
sources = {
    "cmark-gfm": ("https://codeload.github.com/github/cmark-gfm/tar.gz/refs/tags/0.29.0.gfm.13", None),
    "quickjs": ("https://codeload.github.com/quickjs-ng/quickjs/tar.gz/refs/tags/v0.11.0", None),
    "hash-library": ("https://codeload.github.com/stbrumme/hash-library/tar.gz/d389d18112bcf7e4786ec5e8723f3658a7f433d7", None),
    "pugixml": ("https://codeload.github.com/zeux/pugixml/tar.gz/refs/tags/v1.14",
                {"src/pugixml.cpp", "src/pugixml.hpp", "src/pugiconfig.hpp", "LICENSE.md"}),
}
digests = {
    "cmark-gfm": "5abc61798ebd9de5660bc076443c07abad2b8d15dbc11094a3a79644b8ad243a",
    "quickjs": "b456e6aa05522eed9cbf9dec1e947ba1ba6578fd09386391e581339ddabaa641",
    "hash-library": "4a1be717e5b1836c8a4af1b58de54dafc69f0f8f9ffe01fa94fc6b90aa74ae11",
}
for name, (url, selected) in sources.items():
    data = urllib.request.urlopen(url, timeout=45).read()
    if name in digests and hashlib.sha256(data).hexdigest() != digests[name]:
        raise ValueError(name + " archive digest mismatch")
    with tarfile.open(fileobj=io.BytesIO(data), mode="r:gz") as archive:
        for member in archive.getmembers():
            relative = Path(*Path(member.name).parts[1:])
            if not member.isfile() or ".." in relative.parts:
                continue
            if selected is not None and relative.as_posix() not in selected:
                continue
            target = root / name / relative
            target.parent.mkdir(parents=True, exist_ok=True)
            target.write_bytes(archive.extractfile(member).read())
    print(name, len(data), "downloaded")
print("Reapply the documented cmark CMake and hash portability additions after replacing sources.")
target = root / "picosha2"
target.mkdir(exist_ok=True)
for filename in ["picosha2.h", "LICENSE"]:
    url = "https://raw.githubusercontent.com/okdshin/PicoSHA2/27fcf6979298949e8a462e16d09a0351c18fcaf2/" + filename
    (target / filename).write_bytes(urllib.request.urlopen(url, timeout=45).read())
print("picosha2 downloaded")

data = urllib.request.urlopen("https://www.lua.org/ftp/lua-5.4.8.tar.gz", timeout=90).read()
if hashlib.sha256(data).hexdigest() != "4f18ddae154e793e46eeab727c59ef1c0c0c2b744e7b94219710d76f530629ae":
    raise ValueError("Lua archive digest mismatch")
with tarfile.open(fileobj=io.BytesIO(data), mode="r:gz") as archive:
    for member in archive.getmembers():
        relative = Path(*Path(member.name).parts[1:])
        if member.isfile() and ".." not in relative.parts and (relative.parts[0] == "src" or relative.as_posix() == "README"):
            destination = root / "lua" / relative
            destination.parent.mkdir(parents=True, exist_ok=True)
            destination.write_bytes(archive.extractfile(member).read())
print("lua 5.4.8 verified and downloaded; LICENSE.txt is retained from official doc/readme.html")
