#!/usr/bin/env python3
"""Sets the version number in all files which contain it
usage: set_version.py 1.2.3
       set_version.py        shows the versions: the exit code is 1 if they are different
"""
import re
import sys
from pathlib import Path

ROOT = Path(__file__).resolve().parent.parent
# the version is between the two groups
FILES = {
    "library.properties": r"(^version=)[^\r\n]*()",
    "CMakeLists.txt": r"(^project\(\s*TinyHttp\s+VERSION )[\d.]+()",
    "Doxyfile": r"(^PROJECT_NUMBER *=)[^\r\n]*()",
}
# text between the first group and the version
SEPARATORS = {"Doxyfile": " "}


def main():
    if len(sys.argv) > 2:
        sys.exit(__doc__)
    new = sys.argv[1] if len(sys.argv) == 2 else None
    if new is not None and not re.fullmatch(r"\d+\.\d+\.\d+", new):
        sys.exit(f"invalid version '{new}': expected e.g. 1.2.3")

    # check all files before the first one is changed
    texts, versions = {}, {}
    for name, pattern in FILES.items():
        text = (ROOT / name).read_bytes().decode("utf-8")
        found = list(re.finditer(pattern, text, re.MULTILINE))
        if len(found) != 1:
            sys.exit(f"{name}: version not found: nothing has been changed")
        match = found[0]
        versions[name] = text[match.end(1):match.start(2)].strip()
        texts[name] = text[:match.end(1)] + SEPARATORS.get(name, "") + (new or "") + text[match.start(2):]

    for name, old in versions.items():
        if new is None:
            print(f"{name}: {old}")
        else:
            (ROOT / name).write_bytes(texts[name].encode("utf-8"))
            print(f"{name}: {old} -> {new}")
    if new is None and len(set(versions.values())) > 1:
        sys.exit("the versions are different")


if __name__ == "__main__":
    main()
