#!/usr/bin/env python3
"""Run static checkers over the headers, the example programs and the tutorials.

    python3 tools/static_analysis.py                     every checker that is installed
    python3 tools/static_analysis.py clang-tidy cppcheck these ones; they must be installed

The checkers: clang-tidy (with the Clang static analyzer; its settings are in .clang-tidy),
cppcheck, and gcc -fanalyzer. Each one first has to find a bug in a copy of a header, so that
"nothing found" means something. Returns 1 if there is a finding that is not in ACCEPTED.
"""
import argparse
import concurrent.futures
import os
import re
import shutil
import subprocess
import sys
import tempfile
import time
from pathlib import Path

ROOT = Path(__file__).resolve().parent.parent
HEADERS = [ROOT / "include", ROOT / "companion" / "include"]
INCLUDE = [*HEADERS, ROOT / "programs"]
SOURCES = ["examples", "tutorials", "programs"]

# Findings that are wrong: file (or *), a part of the message, and why it cannot happen. "proof"
# means a proof in the folder proofs/, which shows it for all cases.
ACCEPTED = [
    # clang-tidy
    ("sc_file.h", "'memcpy' is not null-terminated", "lb + 1 bytes include the null terminator of b"),
    ("sc_log.h", "inside of critical section", "on purpose: lines stay in order, and the time is limited"),
    ("sc_log.h", "address of a local stack variable", "item != &u.item is checked right before"),
    ("sc_memfile.h", "after it is freed", "only if the new capacity was 0: proof grow_capacity"),
    ("sc_sentinel.h", "allocation size of 0", "realloc(NULL, 0) is malloc(0), also in C23"),
    ("letters.c", "'slots') results in a null pointer", "a map with entries has slots: proof map_grow_table"),
    ("weblog.h", "'slots') results in a null pointer", "the same"),
    ("words.h", "'slots') results in a null pointer", "the same"),
    ("*", "'sizeof(A*)'; pointer to aggregate", "a list of pointers: sizeof *list is the size of a pointer"),
    ("home.c", "'name' results in a dereference", "add() never puts NULL into the list of devices"),
    # gcc, which loses sight of a pointer that is stored through a void*
    ("sc_vec.h", "leak of", "the block is in the vector: proofs vec_push and vec_append_itself"),
    ("sc_pool.h", "leak of", "the slab is in the list: proof pool_any_order"),
    ("sc_ringbuf.h", "leak of", "the block is in the queue, and destroy frees it"),
    ("sc_comp.h", "leak of", "the block is in the list of components"),
    ("sc_string_builder.h", "leak of", "the block is in the builder: proof builder_append"),
    ("sc_string_builder.h", "dereference of NULL", "there is a buffer after reserving: proof builder_finish"),
    ("sc_utf8.h", "buffer over-read", "sc_utf8_encode() returns what it wrote: proof utf8_round_trip"),
    ("sc_utf8.h", "uninitialized value", "the same"),
    ("sc_alloc.h", "leak of", "_sc_block_seal() returns the block: proof alloc_free"),
    ("sc_map.h", "leak of", "the blocks are in the map: proofs map_grow_table and map_grow_entries"),
    ("sc_rc.h", "leak of", "the block goes to the caller: proofs rc_retain and rc_release"),
    ("sc_reftracker.h", "leak of", "the list is in the tracker, and sc_reftracker_free() frees it"),
    ("sc_reftracker.h", "dereference of NULL", "count is only larger than 0 if there is a list"),
    ("sc_reftracker.h", "uninitialized value", "the first `count` elements have been set"),
    ("sc_platform.h", "'free' of 'item' which points to memory on the stack", "sc_log.h: item != &u.item is checked right before"),
    ("sc_file.h", "uninitialized value 'a'", "a is a whole string: strlen() has just measured it"),
    ("letters.c", "dereference of NULL 'text.data'", "a view with a length has data: proof view_slice"),
    # cppcheck
    ("main.c", "condition 'sorted' is redundant", "SC_VEC_AT stops the program without a vector: proof vec_at_pop"),
    ("main.c", "Uninitialized variables: alive.x", "only the first `count` are used, and they come from sc_pool_calloc()"),
    ("sc_alloc.h", "condition 'ptr' is redundant", "every caller of _sc_block_open() has checked it for NULL"),
    ("sc_sentinel.h", "mmap() argument nr 5", "-1 is right for memory without a file (MAP_ANON)"),
]

DEBUG_OPTIONS = "".join(f"#define {name}\n" for name in (
    "SC_DEBUG_SENTINEL", "SC_SENTINEL_GUARD_PAGES", "SC_MEMVIZ", "SC_REF_THREAD_SAFE", "SC_POOL_THREAD_SAFE"))

BUGGY = """
static inline int sc_planted_bug(int n) {
    int *p = (int*)malloc(sizeof *p * 4);
    if (!p) return 0;
    p[0] = n;
    free(p);
    return p[0];
}
"""


def run(command):
    try:
        done = subprocess.run([str(c) for c in command], stdout=subprocess.PIPE, stderr=subprocess.STDOUT,
                              encoding="utf-8", errors="replace", timeout=600)
    except subprocess.TimeoutExpired:
        return "timeout:1:1: error: the checker did not finish"
    return done.stdout


def include(folders):
    return [x for folder in folders for x in ("-I", folder)]


def clang_tidy(file, folders, whole):
    return [TOOLS["clang-tidy"], "--quiet", f"--config-file={ROOT / '.clang-tidy'}", file, "--", "-std=gnu11",
            *(["-Xclang", "-analyzer-opt-analyze-headers"] if whole else []), *include(folders), *EXTRA]


def cppcheck(file, folders, whole):
    return [TOOLS["cppcheck"], "--quiet", "--std=c11", "--platform=unix64", "--library=posix",
            "--enable=warning,performance,portability", "--inline-suppr", "--suppress=missingIncludeSystem",
            "--suppress=normalCheckLevelMaxBranches",
            "--template={file}:{line}:{column}: {severity}: {message} [{id}]",
            "-D__GNUC__=13", "-D__x86_64__=1", "-D_GNU_SOURCE=1", "-DO_CLOEXEC=02000000", "-U_WIN32", "-U_MSC_VER", *include(folders), file]


def gcc(file, folders, whole):
    return [TOOLS["gcc"], "-std=gnu11", "-fanalyzer", "-c", "-o", os.devnull,
            *(["-fkeep-inline-functions", "-fkeep-static-functions"] if whole else []), *include(folders), file]


# For all three: the file, the folders with the headers, and whether to look at every function of
# the headers, also at those that the file does not use.
CHECKERS = {"clang-tidy": clang_tidy, "cppcheck": cppcheck, "gcc": gcc}
TOOLS = {}
EXTRA = []


def findings(text):
    found = []
    for line in text.splitlines():
        match = re.match(r"(.+?):(\d+):(?:\d+:)? (warning|error|performance|portability|style): (.*)", line)
        if match:
            message = re.sub("[\u2018\u2019]", "'", match[4])            # gcc's quotes depend on the language
            found.append((Path(match[1]).name, int(match[2]), message))
    return found


def accepted(finding):
    return any(file in (finding[0], "*") and text in finding[2] for file, text, _ in ACCEPTED)


def main():
    parser = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    parser.add_argument("checkers", nargs="*", help=", ".join(CHECKERS))
    parser.add_argument("-j", type=int, default=os.cpu_count() or 2, help="how many at the same time")
    parser.add_argument("--clang-arg", action="append", default=[], help="one more option for Clang")
    args = parser.parse_args()
    EXTRA.extend(args.clang_arg)
    for name in args.checkers or CHECKERS:
        if name not in CHECKERS:
            sys.exit(f"unknown checker {name}")
        TOOLS[name] = shutil.which(name)
        if not TOOLS[name]:
            if args.checkers:
                sys.exit(f"{name} is not installed")
            print(f"{name} is not installed and left out")
            del TOOLS[name]

    bad = 0
    with tempfile.TemporaryDirectory(prefix="sc_static_") as folder, \
            concurrent.futures.ThreadPoolExecutor(args.j) as pool:
        work = Path(folder)
        names = sorted(h.name for path in HEADERS for h in path.glob("*.h"))
        whole = []
        for name in names:                      # one large file would take much longer
            for suffix, options in ("", ""), ("_debug", DEBUG_OPTIONS):
                whole.append(work / f"{Path(name).stem}{suffix}.c")
                whole[-1].write_text(f'{options}#include "{name}"\nint main(void) {{ return 0; }}\n', encoding="utf-8")
        files = list(whole)
        for path in SOURCES:
            files += sorted((ROOT / path).rglob("*.c"))

        wrong = work / "wrong"
        shutil.copytree(HEADERS[0], wrong)
        text = (HEADERS[0] / "sc_platform.h").read_text(encoding="utf-8")
        end = text.rindex("#endif")
        (wrong / "sc_platform.h").write_text(text[:end] + "#include <stdlib.h>\n" + BUGGY + text[end:], encoding="utf-8")
        test = wrong / "test.c"
        test.write_text('#include "sc_platform.h"\nint main(void) { return 0; }\n', encoding="utf-8")

        for name in TOOLS:
            start = time.time()
            output = run(CHECKERS[name](test, [wrong], True))
            if not any(f[0] == "sc_platform.h" for f in findings(output)):
                print(f"{name} did not find the bug in the test header:\n{output}")
                bad += 1
                continue
            results = pool.map(lambda file: run(CHECKERS[name](file, INCLUDE, file in whole)), files)
            found = {}                          # the finding, and the first file in which it was found
            for file, output in zip(files, results):
                for finding in findings(output):
                    found.setdefault(finding, file)
            new = sorted(f for f in found if not accepted(f))
            for finding in new:
                file = found[finding]
                print(f"{finding[0]}:{finding[1]}: {finding[2]}\n    while checking "
                      f"{file.name if file in whole else file.relative_to(ROOT).as_posix()}")
            bad += len(new)
            print(f"{name}: {len(files)} files, {len(new)} findings, {len(found) - len(new)} accepted, "
                  f"{time.time() - start:.0f} s", flush=True)
    return 1 if bad else 0


if __name__ == "__main__":
    sys.exit(main())
