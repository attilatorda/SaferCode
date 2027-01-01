#!/usr/bin/env python3
"""Compile the C code in README.md and docs/wiki.

    python tools/check_snippets.py [--cc gcc]

A snippet with an #include is a file of its own. Any other snippet is the body of
a function that can use all SaferCode headers. If it needs more declarations, they
are in a comment in front of it, which GitHub does not show:

    <!-- needs: sc_arena_t arena; -->

Snippets with a main() are also run.
"""
import argparse
import os
import pathlib
import re
import subprocess
import sys
import tempfile
from concurrent.futures import ThreadPoolExecutor

ROOT = pathlib.Path(__file__).resolve().parent.parent
INCLUDE = [ROOT / "include", ROOT / "companion" / "include"]
SNIPPET = re.compile(r"(?:<!-- needs: (?P<needs>.*?) -->\n)?```c\n(?P<code>.*?)```", re.S)
WARNINGS = ["-Wall", "-Wextra", "-Werror", "-Wno-unused-variable", "-Wno-unused-but-set-variable"]


def source_of(match):
    code = match["code"]
    headers = sorted(p.name for folder in INCLUDE for p in folder.glob("*.h"))
    prelude = "".join(f'#include "{name}"\n' for name in headers) + "#include <stdio.h>\n"
    prelude += (match["needs"] or "") + "\n"
    if "#include" in code:
        return prelude + code if "main(" not in code else code
    return f"{prelude}void snippet(void);\nvoid snippet(void) {{\n{code}}}\n"


def check(job):
    name, source, cc, folder = job
    file = pathlib.Path(folder) / (re.sub(r"\W", "_", name) + ".c")
    file.write_text(source, encoding="utf-8")
    command = [cc, "-std=gnu11", *WARNINGS, *(f"-I{folder}" for folder in INCLUDE), "-D_CRT_SECURE_NO_WARNINGS"]
    if os.name == "nt":
        command.append("-D__USE_MINGW_ANSI_STDIO=1")
    if "main(" not in source:
        result = subprocess.run([*command, "-fsyntax-only", str(file)], capture_output=True, text=True)
        return name, result.returncode, result.stderr
    program = file.with_suffix(".exe")
    link = ["-lws2_32"] if os.name == "nt" else ["-pthread"]
    result = subprocess.run([*command, str(file), "-o", str(program), *link], capture_output=True, text=True)
    if result.returncode:
        return name, result.returncode, result.stderr
    result = subprocess.run([str(program)], cwd=folder, capture_output=True, text=True, timeout=30)
    return name, result.returncode, result.stdout + result.stderr


def main():
    parser = argparse.ArgumentParser(description=__doc__.splitlines()[0])
    parser.add_argument("--cc", default="cc")
    args = parser.parse_args()
    pages = [ROOT / "README.md", *sorted((ROOT / "docs" / "wiki").glob("*.md"))]
    with tempfile.TemporaryDirectory(ignore_cleanup_errors=True) as folder:
        jobs = []
        for page in pages:
            text = page.read_text(encoding="utf-8")
            for m in SNIPPET.finditer(text):
                line = text.count("\n", 0, m.start("code")) + 1
                jobs.append((f"{page.name}:{line}", source_of(m), args.cc, folder))
        with ThreadPoolExecutor() as pool:
            failed = [(n, out) for n, code, out in pool.map(check, jobs) if code]
    for name, output in failed:
        print(f"{name} does not work:\n{output}")
    links = check_links(pages)
    for problem in links:
        print(problem)
    print(f"{len(jobs)} snippets, {len(failed)} failed; {len(links)} broken links")
    return 1 if failed or links or not jobs else 0


def check_links(pages):
    """Wiki pages link to each other by name, and README.md to files."""
    names = {p.stem for p in pages}
    problems = []
    for page in pages:
        for target in re.findall(r"\]\(([^)#]+)(?:#[^)]*)?\)", page.read_text(encoding="utf-8")):
            if re.match(r"\w+:", target):
                continue
            exists = target in names if page.parent.name == "wiki" else (page.parent / target).exists()
            if not exists:
                problems.append(f"{page.name}: broken link to {target}")
    return problems


if __name__ == "__main__":
    sys.exit(main())
