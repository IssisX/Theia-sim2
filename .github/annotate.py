#!/usr/bin/env python3
"""Turns compiler errors, Gradle failures and failed tests into GitHub check annotations.

Usage: annotate.py LOG [DIR_WITH_JUNIT_XML ...]
"""
import os
import pathlib
import re
import sys
import xml.etree.ElementTree as ET

ROOT = os.environ.get("GITHUB_WORKSPACE", os.getcwd()).rstrip("/") + "/"
MAX = 10  # GitHub keeps ten per step
seen = []


def error(message, title, file=None, line=None):
    where = f"file={file.removeprefix(ROOT)},line={line or 1}," if file else ""
    text = message.strip()[:3500].replace("%", "%25").replace("\r", "").replace("\n", "%0A")
    entry = f"::error {where}title={title}::{text}"
    if entry not in seen:
        seen.append(entry)


log = pathlib.Path(sys.argv[1])
text = log.read_text(errors="replace") if log.exists() else ""

for m in re.finditer(r"^e: (?:file://)?(/\S+?):(\d+):\d+:? (.+)$", text, re.M):
    error(m[3], "Kotlin", m[1], m[2])
for m in re.finditer(r"^(?:C/C\+\+: )?(/\S+?):(\d+)(?::\d+)?: (?:fatal )?error: (.+)$", text, re.M):
    error(m[3], "Compiler", m[1], m[2])
for m in re.finditer(r"^(?:C/C\+\+: )?(?:ld\.lld: error: |CMake Error).*(?:\n.+){0,6}", text, re.M):
    error(m[0], "Native build")

for m in re.finditer(r"^(/\S+?):(\d+): Error: (.+)$", text, re.M):
    error(m[3], "Lint", m[1], m[2])

for folder in sys.argv[2:]:
    for report in sorted(pathlib.Path(folder).rglob("*.xml")):
        for case in ET.parse(report).getroot().iter("testcase"):
            for bad in case.findall("failure") + case.findall("error"):
                detail = "\n".join(filter(None, [bad.get("message"), bad.text, case.findtext("system-out")]))
                error(detail[-3500:], f"Test failed: {case.get('classname')} {case.get('name')}")

for m in re.finditer(r"^\* What went wrong:\n((?:.*\n)+?)(?=\* Try:)", text, re.M):
    error(m[1], "Gradle")

print("\n".join(seen[:MAX]))
if len(seen) > MAX:
    print(f"::notice::{len(seen) - MAX} more errors are in the log")
