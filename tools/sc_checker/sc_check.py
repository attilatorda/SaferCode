#!/usr/bin/env python3
"""Check C code that uses SaferCode. Needs Python 3.9 or newer, and nothing else.

    python sc_check.py src include
    python sc_check.py --fix src
    python sc_check.py --format sarif --output report.sarif src

Exit code 0: nothing found. 1: problems found (see --fail-on). 2: wrong arguments, or
a check that could not run.
"""
from __future__ import annotations

import argparse
import io
import json
import os
import shutil
import subprocess
import sys
import tarfile
from collections import Counter
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parent))

from checks import RULES, SEVERITIES, Finding, Options, Project  # noqa: E402
from checks.source import File  # noqa: E402
from checks.tier1 import double_semicolons  # noqa: E402
from checks.tier3 import dot, temporary_folder  # noqa: E402

SUFFIXES = (".c", ".h", ".inc")
SKIPPED = ("build", "build-*", "build_*", "cmake-build-*", ".*", "node_modules")


class UsageError(Exception):
    pass


def find_files(paths: list[Path]) -> list[Path]:
    found: dict[Path, None] = {}
    for path in paths:
        if path.is_file():
            found[path] = None
        elif path.is_dir():
            for folder, folders, names in os.walk(path):
                folders[:] = sorted(d for d in folders if not any(Path(d).match(s) for s in SKIPPED))
                for name in sorted(names):
                    if name.endswith(SUFFIXES):
                        found[Path(folder) / name] = None
        else:
            raise UsageError(f"{path} does not exist")
    return list(found)


def fix(files: list[File]) -> int:
    """Delete double semicolons. The old file is kept as name.orig."""
    fixed = 0
    for n, file in enumerate(files):
        offsets = {o for o in double_semicolons(file)
                   if not {"double-semicolon", "*"} & file.ignored.get(file.line(o), set())}
        if not offsets:
            continue
        backup = file.path.with_name(file.path.name + ".orig")
        if backup.exists():
            raise UsageError(f"{backup} already exists: look at it and delete it first")
        if file.text.encode("utf-8") != file.path.read_bytes():
            raise UsageError(f"{file.path} is not UTF-8, so it was not changed")
        shutil.copy2(file.path, backup)
        file.path.write_bytes("".join(c for i, c in enumerate(file.text) if i not in offsets).encode("utf-8"))
        files[n] = File.load(file.path)
        fixed += len(offsets)
    return fixed


def load_baseline(what: str, folder: Path) -> list[File]:
    """Headers from a folder, or from a commit or tag of the repository around here."""
    if not Path(what).is_dir():
        top = subprocess.run(["git", "rev-parse", "--show-toplevel"], capture_output=True, text=True)
        archive = subprocess.run(["git", "archive", "--format=tar", "--end-of-options", what],
                                 capture_output=True, cwd=top.stdout.strip() or None)
        if top.returncode or archive.returncode:
            raise UsageError(f"--baseline: {what} is neither a folder nor a commit")
        with tarfile.open(fileobj=io.BytesIO(archive.stdout)) as tar:
            for member in tar.getmembers():
                target = (folder / member.name).resolve()
                if member.isfile() and target.suffix == ".h" and folder.resolve() in target.parents:
                    target.parent.mkdir(parents=True, exist_ok=True)
                    target.write_bytes(tar.extractfile(member).read())      # type: ignore[union-attr]
        what = str(folder)
    return [File.load(p) for p in find_files([Path(what)]) if p.suffix == ".h"]


# ---- reports -----------------------------------------------------------------

def as_text(findings: list[Finding], files: int) -> str:
    lines = [f"{f.path.as_posix()}:{f.line}:{f.column}: {f.severity}: {f.message} [{f.rule}]" for f in findings]
    counts: dict[Path, Counter] = {}
    for f in findings:
        counts.setdefault(f.path, Counter())[f.severity] += 1
    if counts:
        width = max(len(p.as_posix()) for p in counts)
        lines += ["", f"{'':{width}}  errors  warnings  notes"]
        for path, c in sorted(counts.items(), key=lambda x: (-x[1]["error"], -x[1]["warning"], -x[1]["note"], x[0])):
            lines.append(f"{path.as_posix():{width}}  {c['error']:6}  {c['warning']:8}  {c['note']:5}")
        lines.append("")
    total = Counter(f.severity for f in findings)
    lines.append(f"{files} files: {total['error']} errors, {total['warning']} warnings, {total['note']} notes")
    return "\n".join(lines) + "\n"


def as_json(findings: list[Finding], files: int) -> str:
    return json.dumps({"files": files, "findings": [
        {"rule": f.rule, "severity": f.severity, "file": f.path.as_posix(), "line": f.line, "column": f.column,
         "message": f.message} for f in findings]}, indent=2) + "\n"


def as_sarif(findings: list[Finding], files: int) -> str:
    """SARIF 2.1.0, which GitHub's code scanning and many editors can show."""
    rules = [{"id": r.name, "shortDescription": {"text": r.summary}, "defaultConfiguration": {"level": r.severity}}
             for r in RULES.values()]
    results = [{"ruleId": f.rule, "level": f.severity, "message": {"text": f.message},
                "locations": [{"physicalLocation": {"artifactLocation": {"uri": f.path.as_posix()},
                                                    "region": {"startLine": f.line, "startColumn": f.column}}}]}
               for f in findings]
    return json.dumps({
        "$schema": "https://json.schemastore.org/sarif-2.1.0.json",
        "version": "2.1.0",
        "runs": [{"tool": {"driver": {"name": "sc_checker",
                                      "informationUri": "https://github.com/attilatorda/SaferCode",
                                      "rules": rules}},
                  "results": results}]}, indent=2) + "\n"


FORMATS = {"text": as_text, "json": as_json, "sarif": as_sarif}


# ---- the program -------------------------------------------------------------

def run(project: Project, names: list[str]) -> tuple[list[Finding], list[str]]:
    findings, failures = [], []
    for name in names:
        try:
            findings += RULES[name].findings(project)
        except Exception as error:      # one broken check must not hide the results of the others
            failures.append(f"the check {name} failed: {type(error).__name__}: {error}")
    findings.sort(key=lambda f: (f.path.as_posix(), f.line, f.column, f.rule))
    return findings, failures


def arguments(argv: list[str] | None) -> argparse.Namespace:
    parser = argparse.ArgumentParser(prog="sc_check.py", description="Check C code that uses SaferCode.")
    add = parser.add_argument
    add("paths", nargs="*", type=Path, default=[Path(".")], help="files and folders (default: this folder)")
    add("--tier", type=int, choices=(1, 2, 3), default=3, help="run only the rules up to this tier")
    add("--only", metavar="RULES", default="", help="run only these rules, separated by commas")
    add("--disable", metavar="RULES", default="", help="leave these rules out")
    add("--list-rules", action="store_true", help="show all rules")
    add("--fix", action="store_true", help="delete double semicolons; keeps the old files as *.orig")
    add("--format", choices=sorted(FORMATS), default="text")
    add("--output", type=Path, metavar="FILE", help="write the report to a file")
    add("--graph", type=Path, metavar="FILE", help="write the include graph for Graphviz")
    add("--fail-on", choices=SEVERITIES, default="warning", help="the lowest severity for exit code 1")
    add("--baseline", metavar="WHAT", help="the previous version, for version-bump and abi-break: a folder, "
                                           "commit or tag")
    add("--cc", metavar="COMPILER", help="GCC or Clang, for abi-break")
    add("-I", dest="include", action="append", type=Path, default=[], metavar="DIR", help="more folders with headers")
    add("--max-macro-depth", type=int, default=3, metavar="N")
    add("--max-function-lines", type=int, default=100, metavar="N")
    return parser.parse_args(argv)


def selected(args: argparse.Namespace) -> list[str]:
    only, disabled = ([n for n in text.split(",") if n] for text in (args.only, args.disable))
    for name in only + disabled:
        if name not in RULES:
            raise UsageError(f"there is no rule {name}; see --list-rules")
    return [r.name for r in RULES.values()
            if r.tier <= args.tier and (not only or r.name in only) and r.name not in disabled]


def main(argv: list[str] | None = None) -> int:
    args = arguments(argv)
    if args.list_rules:
        for r in RULES.values():
            print(f"{r.name:20} tier {r.tier}  {r.severity:8} {r.summary}")
        return 0
    try:
        names = selected(args)
        files = [File.load(p) for p in find_files(args.paths)]
        if not files:
            raise UsageError("there are no C files")
        if args.fix:
            print(f"{fix(files)} double semicolons deleted", file=sys.stderr)
        with temporary_folder() as folder:
            baseline = load_baseline(args.baseline, folder) if args.baseline else []
            project = Project(files, Options(args.max_macro_depth, args.max_function_lines, args.include,
                                             baseline, args.cc))
            findings, failures = run(project, names)
        report = FORMATS[args.format](findings, len(files))
        if args.graph:
            args.graph.write_text(dot(project), encoding="utf-8")
        if args.output:
            args.output.write_text(report, encoding="utf-8")
        else:
            sys.stdout.write(report)
    except (UsageError, OSError) as error:
        print(f"sc_check: {error}", file=sys.stderr)
        return 2
    for failure in failures:
        print(f"sc_check: {failure}", file=sys.stderr)
    limit = SEVERITIES.index(args.fail_on)
    return 2 if failures else int(any(SEVERITIES.index(f.severity) >= limit for f in findings))


if __name__ == "__main__":
    raise SystemExit(main())
