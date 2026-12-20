#!/usr/bin/env python3
"""Build the release files from the compiled exes. Standard library only.

    python tools/package.py [--bin build/mingw-x64/bin] [--out build/release] [--expect 1.2.0]

Writes LogViewNG-<version>.zip (the viewer), lv_report-<version>.zip (command line
tool + MCP server) and release-notes.md (from VersionHistory.md). Fails when the
version differs between the places that hold it, or from --expect (the release tag).
"""
import argparse
import re
import subprocess
import sys
import zipfile
from pathlib import Path

ROOT = Path(__file__).resolve().parent.parent
TEXTS = ROOT / "tools" / "package"


def read(rel):
    return (ROOT / rel).read_text(encoding="utf-8")


def source_version():
    rc = read("src/logview.rc")
    found = {
        "logview.rc FILEVERSION": re.search(r"FILEVERSION\s+([\d,]+)", rc)[1].replace(",", "."),
        "logview.rc PRODUCTVERSION": re.search(r"PRODUCTVERSION\s+([\d,]+)", rc)[1].replace(",", "."),
        "logview.rc FileVersion": re.search(r'"FileVersion",\s*"([\d.]+)"', rc)[1],
        "logview.rc ProductVersion": re.search(r'"ProductVersion",\s*"([\d.]+)"', rc)[1],
        "logview.manifest": re.search(r'name="LogViewNG" version="([\d.]+)"', read("src/logview.manifest"))[1],
        "Mcp.cpp kVersion": re.search(r'kVersion = "([\d.]+)"', read("src/report/Mcp.cpp"))[1],
    }
    short = {k: ".".join(v.split(".")[:3]) for k, v in found.items()}
    if len(set(short.values())) != 1:
        sys.exit("versions differ: " + ", ".join(f"{k}={v}" for k, v in short.items()))
    return next(iter(short.values()))


def history(version):
    """VersionHistory sections from `version` down to the last tagged release."""
    parts = re.split(r"^## (?=\d)", read("VersionHistory.md"), flags=re.M)[1:]
    sections = [(p.split()[0], p.split("\n", 1)[1].strip()) for p in parts]
    if not sections or sections[0][0] != version:
        sys.exit(f"VersionHistory.md does not start with a section for {version}")
    tags = set(subprocess.run(["git", "tag", "-l"], cwd=ROOT, capture_output=True, text=True, check=True)
               .stdout.split())
    out = [sections[0]]
    for s in sections[1:]:
        if s[0] in tags or not tags:
            break
        out.append(s)
    return out


def release_notes(version, sections):
    out = [
        "| Download | What it is |",
        "|---|---|",
        f"| `LogViewNG-{version}.zip` | The log viewer. Unzip and run `LogView.exe`. |",
        f"| `lv_report-{version}.zip` | The same analysis on the command line and as an MCP server "
        "for AI assistants such as Claude Code. Setup is in its `ReadMe.txt`. |",
        "",
        "Windows 10/11, 64-bit. No installer, no other dependencies.",
        "",
    ]
    for v, body in sections:
        if v != version:
            out += [f"## Also new since the last release ({v})", ""]
        out += [body, ""]
    out.append("Manual: http://www.kurrat.ch/logview/manual.html")
    return "\n".join(out) + "\n"


def make_zip(path, exe, readme, version):
    def text(name):
        s = (TEXTS / name).read_text(encoding="utf-8").replace("@VERSION@", version)
        return s.replace("\n", "\r\n").encode("utf-8")

    with zipfile.ZipFile(path, "w", zipfile.ZIP_DEFLATED, compresslevel=9) as z:
        z.write(exe, exe.name)
        z.writestr("ReadMe.txt", text(readme))
        z.writestr("License.txt", text("License.txt"))
    print(f"{path}  {path.stat().st_size:,} bytes")


def main():
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument("--bin", default=ROOT / "build/mingw-x64/bin", type=Path)
    ap.add_argument("--out", default=ROOT / "build/release", type=Path)
    ap.add_argument("--expect", default="", help="fail unless this is the version")
    a = ap.parse_args()

    version = source_version()
    if a.expect and a.expect != version:
        sys.exit(f"tag {a.expect} does not match the version in the sources ({version})")
    sections = history(version)

    a.out.mkdir(parents=True, exist_ok=True)
    make_zip(a.out / f"LogViewNG-{version}.zip", a.bin / "LogView.exe", "ReadMe-LogView.txt", version)
    make_zip(a.out / f"lv_report-{version}.zip", a.bin / "lv_report.exe", "ReadMe-lv_report.txt", version)
    (a.out / "release-notes.md").write_text(release_notes(version, sections), encoding="utf-8", newline="\n")


if __name__ == "__main__":
    main()
