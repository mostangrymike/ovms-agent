#!/usr/bin/env python3
"""Host-side checks: C89 syntax for build entry TUs and documentation sanity.

Entry TUs are SRC/*.C files referenced by BUILD*.COM or defining main().
Files needing VMS-only headers (or the VMS fopen extension) are skipped with
reasons; the native OpenVMS @BUILD remains the authoritative gate.
"""
import glob
import os
import re
import subprocess
import sys

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))

EXCLUDED = {
    "ANSI_TERM.C": "includes <dcdef.h> (VMS only)",
    "EDIT_TXN_CREATE_ROLLBACK_TEST.C": "includes <unixio.h> (VMS only)",
    "RMS_WRITE.C": "includes <unixio.h> (VMS only)",
    "SECRET_INPUT.C": "includes <descrip.h> (VMS only)",
    "LLM_SSE.C": "uses VMS fopen() extension arguments",
    "PLUGIN_MANAGER.C": "uses VMS system-service headers",
    "LSP_CLIENT.C": "uses VMS system-service headers",
    "SERVER_HTTP.C": "uses VMS TCP/IP socket headers",
    "M322_SERVER_TEST.C": "uses VMS TCP/IP socket headers",
    "M324_SERVICE_TEST.C": "uses VMS TCP/IP socket headers",
    "MAIN.C": "includes TUI_MAIN.INC (<descrip.h>, VMS only)",
}


def entry_files():
    build_text = ""
    for path in glob.glob(os.path.join(ROOT, "BUILD*.COM")):
        with open(path, errors="replace") as handle:
            build_text += handle.read().lower()

    entries = []
    for path in sorted(glob.glob(os.path.join(ROOT, "SRC", "*.C"))):
        name = os.path.basename(path)
        with open(path, errors="replace") as handle:
            text = handle.read()
        if name.lower() in build_text or re.search(r"\bmain\s*\(", text):
            entries.append(path)
    return entries


def check_syntax():
    failures = []
    checked = 0
    skipped = 0

    for path in entry_files():
        name = os.path.basename(path)
        if name in EXCLUDED:
            skipped += 1
            continue
        checked += 1
        result = subprocess.run(
            ["clang", "-x", "c", "-std=c89", "-fsyntax-only",
             "-Wno-everything", "-I", os.path.join(ROOT, "SRC"), path],
            capture_output=True, text=True, timeout=180,
        )
        if result.returncode != 0:
            errors = [line for line in result.stderr.splitlines()
                      if "error:" in line]
            failures.append((name, errors[:3]))

    print(f"syntax: checked={checked} skipped={skipped} "
          f"failed={len(failures)}")
    for name, errors in failures:
        print(f"FAIL {name}")
        for error in errors:
            print(f"  {error}")
    return not failures


def check_docs():
    failures = []
    files = (
        glob.glob(os.path.join(ROOT, "*.MD"))
        + glob.glob(os.path.join(ROOT, "DOC", "*.MD"))
        + glob.glob(os.path.join(ROOT, "LANGUAGE", "*.MD"))
        + glob.glob(os.path.join(ROOT, "KNOWLEDGE", "*.MD"))
    )

    for path in sorted(files):
        with open(path, errors="replace") as handle:
            text = handle.read()

        if text.count("```") % 2 != 0:
            failures.append(f"{path}: unbalanced code fences")

        for target in re.findall(r"\]\(([^)]+)\)", text):
            target = target.strip().split("#")[0]
            if not target or target.startswith(("http://", "https://",
                                                 "mailto:")):
                continue
            resolved = os.path.normpath(
                os.path.join(os.path.dirname(path), target))
            if not os.path.exists(resolved):
                failures.append(f"{path}: missing link target {target}")

    print(f"docs: checked={len(files)} failed={len(failures)}")
    for failure in failures:
        print(f"FAIL {failure}")
    return not failures


def main():
    ok = check_syntax()
    ok = check_docs() and ok
    print("host checks passed" if ok else "host checks FAILED")
    return 0 if ok else 1


if __name__ == "__main__":
    sys.exit(main())
