#!/usr/bin/env python3
"""Put the download links of the newest release into README.md (between the LATEST-RELEASE markers).

    update_readme_release.py README.md <owner/repo> <tag> <true|false> <folder with the release files>

A release has exactly one Linux AppImage and one Windows zip (the installer-free builds: the
Windows zip installs itself and creates a Start Menu shortcut; the AppImage adds a desktop entry).
"""
import os
import sys
from urllib.parse import quote

readme, repo, tag, prerelease, files_dir = sys.argv[1:6]
prerelease = prerelease.lower() == "true"

files = sorted(f for f in os.listdir(files_dir) if os.path.isfile(os.path.join(files_dir, f)))
if not files:
    sys.exit("no release files in " + files_dir)

entries = {"linux": [], "windows": []}
unknown = []
for name in files:
    low = name.lower()
    if low.endswith(".appimage"):
        entries["linux"].append((name, "Linux (x86_64)",
                                 "`chmod +x` it, then run it. It installs itself, adds a launcher to your applications list and updates itself."))
    elif low.endswith(".zip"):
        entries["windows"].append((name, "Windows 10/11",
                                   "Unzip it and run `rancha.exe`. It installs itself, adds a Start Menu shortcut and updates itself."))
    else:
        unknown.append(name)

if unknown:
    sys.exit("unexpected release files: " + ", ".join(unknown))
for platform in ("linux", "windows"):
    if len(entries[platform]) != 1:
        sys.exit(f"expected exactly one {platform} release file, found {len(entries[platform])}")

rows = []
for platform in ("linux", "windows"):
    for name, system, note in entries[platform]:
        url = f"https://github.com/{repo}/releases/download/{quote(tag)}/{quote(name)}"
        rows.append(f"| {system} | [{name}]({url}) | {note} |")

release_url = f"https://github.com/{repo}/releases/tag/{quote(tag)}"
lines = [
    "<!-- LATEST-RELEASE:START -->",
    f"Latest release: **[{tag}]({release_url})**" + (" *(pre-release)*" if prerelease else ""),
    "",
    "| System | File | Notes |",
    "| --- | --- | --- |",
    *rows,
    "",
    f"All releases and older versions: [Releases page](https://github.com/{repo}/releases).",
    "<!-- LATEST-RELEASE:END -->",
]
block = "\n".join(lines)

text = open(readme, encoding="utf-8").read()
start = "<!-- LATEST-RELEASE:START -->"
end = "<!-- LATEST-RELEASE:END -->"
i = text.find(start)
j = text.find(end, i + len(start)) if i >= 0 else -1
if i < 0 or j < 0:
    sys.exit("README.md has no LATEST-RELEASE markers")
open(readme, "w", encoding="utf-8").write(text[:i] + block + text[j + len(end):])
print("README updated for", tag, "with", len(rows), "files")
