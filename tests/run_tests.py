#!/usr/bin/env python3
"""Headless checks for LogViewNG. Standard library only.

    python tests/run_tests.py [--bin build/mingw-x64/bin] [--gui]

Covers: the unit tests of the core (lv_tests, tests/unit/), the exes need only
Windows system DLLs, every log format is detected and
parsed as expected (tests/samples/, all made-up data), lv_probe's self-checks, and
the lv_report MCP server. --gui also starts LogView.exe on a sample for a few
seconds; that touches the user's LogViewNG settings, so it is meant for CI.
"""
import argparse
import gzip
import json
import re
import struct
import subprocess
import sys
import tempfile
import zipfile
from pathlib import Path

SAMPLES = Path(__file__).resolve().parent / "samples"

# file -> (format, lines, warnings, errors, threads)
EXPECTED = {
    "apache-access.log": ("Apache access", 12, 2, 1, 4),
    "apache-error.log": ("Apache error", 11, 1, 2, 6),
    "bionex-log.txt": ("BioNex", 10, 1, 1, 1),
    "buildmonitor.log": ("BuildMonitor", 10, 1, 1, 3),
    "director.log": ("Director/FlowPilot", 13, 2, 1, 1),
    "eventlog.evtx": ("Windows event log", 5, 2, 1, 3),
    "evoware.log": ("EVOware/Gemini", 14, 0, 0, 3),
    "fluentcontrol.ulf": ("FluentControl ULF", 12, 3, 1, 2),
    "generic.log": ("Generic", 10, 1, 1, 4),
    "iis-w3c.log": ("IIS/W3C", 14, 2, 1, 4),
    "jsonlines.jsonl": ("JSON lines", 8, 1, 1, 4),
    "logcat.log": ("Android logcat", 9, 1, 2, 4),
    "logfmt.log": ("logfmt", 6, 1, 1, 3),
    "nginx-error.log": ("nginx error", 6, 1, 2, 4),
    "nimbra.log": ("Nimbra", 13, 2, 4, 3),
    "pegasus.log": ("Pegasus", 51, 3, 2, 2),
    "syslog.log": ("Syslog", 9, 1, 1, 7),
    "zed.log": ("Zed", 10, 1, 1, 3),
}

MCP_TOOLS = {
    "log_overview", "log_tests", "log_operations", "log_anomalies", "log_top",
    "log_template_lines", "log_window", "log_find", "log_find_in_files", "log_list",
}

SYSTEM_DLLS = {
    "advapi32.dll", "comctl32.dll", "comdlg32.dll", "d2d1.dll", "dwmapi.dll", "dwrite.dll",
    "gdi32.dll", "kernel32.dll", "ole32.dll", "oleaut32.dll", "shell32.dll", "shlwapi.dll",
    "user32.dll", "uxtheme.dll", "version.dll", "windowscodecs.dll",
}

failures = 0


def check(name, ok, detail=""):
    global failures
    print(f"{'ok  ' if ok else 'FAIL'} {name}" + (f"  ({detail})" if detail and not ok else ""))
    failures += not ok


def run(args, timeout=60, **kw):
    return subprocess.run([str(a) for a in args], capture_output=True, timeout=timeout, **kw)


def imported_dlls(exe):
    """DLL names from a PE32+ import directory."""
    b = exe.read_bytes()
    pe = struct.unpack_from("<I", b, 0x3C)[0]
    nsec, optsize = struct.unpack_from("<H", b, pe + 6)[0], struct.unpack_from("<H", b, pe + 20)[0]
    opt = pe + 24
    if struct.unpack_from("<H", b, opt)[0] != 0x20B:
        raise ValueError("not a 64-bit exe")
    sections = [struct.unpack_from("<IIII", b, opt + optsize + 40 * i + 8) for i in range(nsec)]

    def offset(rva):
        for vsize, va, rawsize, raw in sections:
            if va <= rva < va + max(vsize, rawsize):
                return rva - va + raw
        raise ValueError("bad RVA")

    names = set()
    for directory, size, name_at in ((1, 20, 12), (13, 32, 4)):  # imports, delay imports
        rva = struct.unpack_from("<I", b, opt + 112 + 8 * directory)[0]
        pos = offset(rva) if rva else None
        while pos is not None:
            name = struct.unpack_from("<I", b, pos + name_at)[0]
            if not name:
                break
            at = offset(name)
            names.add(b[at:b.index(b"\0", at)].decode().lower())
            pos += size
    return names


def test_standalone(bin_dir):
    for exe in ("LogView.exe", "lv_report.exe"):
        dlls = imported_dlls(bin_dir / exe)
        extra = {d for d in dlls if d not in SYSTEM_DLLS and not d.startswith("api-ms-win-crt-")}
        check(f"{exe} needs only system DLLs", bool(dlls) and not extra, ", ".join(sorted(extra)))


def test_units(bin_dir):
    r = run([bin_dir / "lv_tests.exe"], timeout=300)
    out = r.stdout.decode("utf-8", errors="replace")
    summary = next((l for l in out.splitlines() if "test cases:" in l), "no summary")
    check("unit tests (lv_tests)", r.returncode == 0, summary)
    if r.returncode:
        print(out)


def test_report(bin_dir, path, expected):
    r = run([bin_dir / "lv_report.exe", path, "--json"])
    if r.returncode:
        check(f"lv_report {path.name}", False, r.stderr.decode(errors="replace").strip())
        return None
    d = json.loads(r.stdout.decode("utf-8"))
    o = d["overview"]
    got = tuple(o[k] for k in ("format", "lines", "warnings", "errors", "threadCount"))
    check(f"lv_report {path.name}", got == expected, f"expected {expected}, got {got}")
    return d


def test_probe(bin_dir, path, cwd):
    r = run([bin_dir / "lv_probe.exe", path, "0"], cwd=cwd)
    out = r.stdout.decode("utf-8", errors="replace")
    bad = [l.strip() for l in out.splitlines() if re.search(r"MISMATCH|FAILED|\bBAD\b|\bCHECK\b|=NO\b", l)]
    check(f"lv_probe {path.name}", r.returncode == 0 and not bad and "== incremental feed" in out,
          f"exit {r.returncode}; " + " | ".join(bad))
    return out


def test_mcp(bin_dir):
    log = str(SAMPLES / "pegasus.log")
    calls = [
        ("initialize", {"protocolVersion": "2025-06-18", "capabilities": {},
                        "clientInfo": {"name": "run_tests", "version": "1"}}),
        ("tools/list", {}),
        ("tools/call", {"name": "log_overview", "arguments": {"path": log}}),
        ("tools/call", {"name": "log_operations", "arguments": {"path": log}}),
    ]
    text = "".join(json.dumps({"jsonrpc": "2.0", "id": i, "method": m, "params": p}) + "\n"
                   for i, (m, p) in enumerate(calls))
    r = run([bin_dir / "lv_report.exe", "--mcp"], input=text.encode())
    replies = {m["id"]: m.get("result", {}) for m in map(json.loads, r.stdout.decode("utf-8").splitlines())}
    check("MCP initialize", replies.get(0, {}).get("serverInfo", {}).get("name") == "logview")
    tools = {t["name"] for t in replies.get(1, {}).get("tools", [])}
    check("MCP tools/list", tools == MCP_TOOLS, f"differs: {sorted(tools ^ MCP_TOOLS)}")
    for i, want in ((2, "Pegasus"), (3, "Sending command")):
        res = replies.get(i, {})
        body = "".join(c.get("text", "") for c in res.get("content", []))
        check(f"MCP {calls[i][1]['name']}", not res.get("isError") and want in body, body[:200])


def test_gui(bin_dir):
    p = subprocess.Popen([str(bin_dir / "LogView.exe"), str(SAMPLES / "pegasus.log")])
    try:
        check("LogView.exe starts", False, f"exited with {p.wait(timeout=8)}")
    except subprocess.TimeoutExpired:
        p.kill()
        check("LogView.exe starts", True)


def main():
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument("--bin", default="build/mingw-x64/bin", type=Path)
    ap.add_argument("--gui", action="store_true")
    a = ap.parse_args()
    bin_dir = a.bin.resolve()

    test_units(bin_dir)
    test_standalone(bin_dir)
    check("every sample has an expectation", {p.name for p in SAMPLES.iterdir()} == set(EXPECTED))
    with tempfile.TemporaryDirectory() as tmp:
        for name, expected in EXPECTED.items():
            report = test_report(bin_dir, SAMPLES / name, expected)
            probe = test_probe(bin_dir, SAMPLES / name, tmp)
            if name == "pegasus.log":
                check("Pegasus checksums", "crcOk=51 " in probe)
                tests = json.dumps(report["tests"]) if report else ""
                check("failed unit test is reported", "TestPump" in tests and "testpump.pts:27" in tests, tests)
                kinds = {f["kind"] for f in report["anomalies"]["findings"]} if report else set()
                check("slow operation is found", "slow-span" in kinds, str(kinds))
        zlf = Path(tmp) / "rotated.zlf"  # rotated FluentControl logs are zipped .ulf files
        with zipfile.ZipFile(zlf, "w", zipfile.ZIP_DEFLATED) as z:
            z.write(SAMPLES / "fluentcontrol.ulf", "fluentcontrol.ulf")
        test_report(bin_dir, zlf, EXPECTED["fluentcontrol.ulf"])
        gz = Path(tmp) / "syslog.log.2.gz"  # as logrotate leaves them
        gz.write_bytes(gzip.compress((SAMPLES / "syslog.log").read_bytes()))
        test_report(bin_dir, gz, EXPECTED["syslog.log"])
        text = (SAMPLES / "generic.log").read_bytes().decode("utf-8")
        for name, encoding in (("utf16.log", "utf-16"), ("utf16-nomark.log", "utf-16-le"),
                               ("utf16-be.log", "utf-16-be")):
            (Path(tmp) / name).write_bytes(text.encode(encoding))
            test_report(bin_dir, Path(tmp) / name, EXPECTED["generic.log"])
            test_probe(bin_dir, Path(tmp) / name, tmp)
    test_mcp(bin_dir)
    if a.gui:
        test_gui(bin_dir)

    print(f"\n{failures} check(s) failed" if failures else "\nall checks passed")
    return 1 if failures else 0


if __name__ == "__main__":
    sys.exit(main())
