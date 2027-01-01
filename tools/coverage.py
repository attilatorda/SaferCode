#!/usr/bin/env python3
"""Line coverage of the SaferCode headers, measured by the test suite.

    cmake --preset coverage
    cmake --build --preset coverage
    ctest --preset coverage
    python tools/coverage.py build/coverage [--min 90] [--missing]

A header is compiled into many test files. A line counts as covered if any of
them has run it.
"""
import argparse
import json
import pathlib
import subprocess
import sys
from collections import defaultdict
from concurrent.futures import ThreadPoolExecutor


def gcov(build, data_file, tool):
    result = subprocess.run([tool, "--json-format", "--stdout", str(data_file)],
                            cwd=build, capture_output=True, text=True, encoding="utf-8", check=True)
    return [json.loads(line) for line in result.stdout.splitlines() if line.strip()]


def main():
    parser = argparse.ArgumentParser(description=__doc__.splitlines()[0])
    parser.add_argument("build", type=pathlib.Path)
    parser.add_argument("--min", type=float, default=0, help="fail below this percentage")
    parser.add_argument("--missing", action="store_true", help="list the lines that were not run")
    parser.add_argument("--gcov", default="gcov")
    args = parser.parse_args()

    root = pathlib.Path(__file__).resolve().parent.parent
    include = (root / "include", root / "companion" / "include")
    build = args.build.resolve()
    notes = sorted(build.rglob("*.gcno"))
    if not notes:
        sys.exit(f"{build} has no coverage data; see the instructions in {__file__}")

    # Results from before the last build do not fit the program any more, and gcov
    # refuses them. A file without results never ran; its lines still count.
    for note in notes:
        data = note.with_suffix(".gcda")
        if data.exists() and data.stat().st_mtime < note.stat().st_mtime:
            data.unlink()
    inputs = [p.with_suffix(".gcda") if p.with_suffix(".gcda").exists() else p for p in notes]
    hits = defaultdict(lambda: defaultdict(int))
    with ThreadPoolExecutor() as pool:
        for reports in pool.map(lambda p: gcov(build, p, args.gcov), inputs):
            for report in reports:
                folder = pathlib.Path(report.get("current_working_directory", build))
                for file in report["files"]:
                    path = (folder / file["file"]).resolve()
                    if path.parent not in include:
                        continue
                    for line in file["lines"]:
                        hits[path.name][line["line_number"]] += line["count"]

    total = covered = 0
    print("| Header | Lines | Covered |\n|---|---:|---:|")
    for name in sorted(hits):
        lines = hits[name]
        run = sum(1 for count in lines.values() if count)
        total, covered = total + len(lines), covered + run
        print(f"| `{name}` | {len(lines)} | {100 * run / len(lines):.1f}% |")
        if args.missing and run < len(lines):
            print("    not run:", ", ".join(str(n) for n in sorted(lines) if not lines[n]))
    percent = 100 * covered / total if total else 0
    print(f"| **All** | **{total}** | **{percent:.1f}%** |")
    return 0 if percent >= args.min else 1


if __name__ == "__main__":
    sys.exit(main())
