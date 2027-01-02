#!/usr/bin/env python3
"""Prove properties of the SaferCode headers with CBMC.

    python3 proofs/run_proofs.py                 all proofs
    python3 proofs/run_proofs.py money utf8_cut  a file, or single proofs
    python3 proofs/run_proofs.py --bugs          put bugs into copies of the headers;
                                                 each one must make its proof fail
    python3 proofs/run_proofs.py --list          what is proved

Needs cbmc 6 with goto-cc and goto-instrument, and bitwuzla, all in the PATH or in the
folder --tools. proofs/get_tools.sh downloads them for Linux. See proofs/README.md.
"""
import argparse
import concurrent.futures
import json
import os
import re
import shutil
import subprocess
import sys
import tempfile
import time
from pathlib import Path

HERE = Path(__file__).resolve().parent
ROOT = HERE.parent
HEADERS = [ROOT / "include", ROOT / "companion" / "include"]

CHECKS = """--bounds-check --pointer-check --pointer-overflow-check --pointer-primitive-check
            --div-by-zero-check --signed-overflow-check --undefined-shift-check
            --memory-leak-check --malloc-may-fail --malloc-fail-null
            --unwinding-assertions --object-bits 10 --drop-unused-functions --slice-formula""".split()
SOLVERS = {"minisat": [], "cadical": ["--sat-solver", "cadical"], "bitwuzla": ["--bitwuzla"]}

# What `uses:` in a proof can name: real functions, and what stands in for them.
STAND_INS = {
    "any-checksum": {"_sc_block_check": "model_block_check"},
    "contract-of-alloc": {"_sc_alloc_from_at": "model_alloc", "_sc_realloc_at": "model_realloc",
                          "_sc_free_at": "model_free"},
    "contract-of-grow": {"_sc_grow_capacity": "model_grow_capacity"},
    "other-threads": {"_sc_mutex_lock": "model_lock", "_sc_mutex_unlock": "model_unlock",
                      "_sc_cond_signal": "model_signal", "_sc_cond_wait": "model_wait",
                      "_sc_cond_wait_ms": "model_wait_ms", "_sc_clock_ms": "model_clock"},
    "contract-of-unlink": {"_sc_map_unlink": "model_unlink"},
    "contract-of-to-u64": {"sc_view_to_u64": "model_to_u64"},
    "contract-of-decode": {"_sc_utf8_decode": "model_decode"},
    "length-of-decode": {"_sc_utf8_decode": "model_decode_length"},
    "definition-of-memchr": {"memchr": "model_memchr", "memcmp": "model_memcmp"},
    "contract-of-find": {"sc_view_find": "model_find"},
    "simple-find": {"sc_view_find": "simple_find"},
    "exact-shares": {"_sc_money_muldiv": "model_share"},
    "small-shares": {"_sc_money_muldiv": "model_small_share"},
    "contract-of-muldiv": {"_sc_money_muldiv": "model_muldiv"},
}
KEYS = ("solver", "unwind", "uses", "loops", "bug")
LOOP_KEYS = ("invariant", "assigns", "decreases")


class Proof:
    def __init__(self, file, name, comment, loops):
        self.file, self.name = file, name
        self.text, self.bugs, settings = [], [], {"solver": "minisat", "unwind": "3", "uses": "", "loops": ""}
        for key, value in fields(comment, KEYS):
            if key is None:
                self.text.append(value)
            elif key == "bug":
                header, change = value.split(":", 1)
                old, new = change.split("=>")
                self.bugs.append((header.strip(), old.strip(), new.strip()))
            else:
                settings[key] = value
        self.text = " ".join(" ".join(self.text).split())
        self.solver, self.unwind = settings["solver"], settings["unwind"]
        self.uses = settings["uses"].split()
        self.loops = [loops[name] for name in settings["loops"].split()]


def fields(comment, keys):
    """Lines `key: value`, which may continue on indented lines. Other text has the key None."""
    result = []
    for line in comment.splitlines():
        line = re.sub(r"^\s*(/\*+|\*(?!/))? ?", "", line).replace("*/", "").rstrip()
        match = re.match(r"(\w+): +(.*)", line)
        if match and match[1] in keys:
            result.append([match[1], match[2]])
        elif result and result[-1][0] and line.startswith("  "):
            result[-1][1] += " " + line.strip()
        else:
            result.append([None, line])
    return result


def read_proofs():
    proofs = []
    for file in sorted(HERE.glob("*.c")):
        source = file.read_text(encoding="utf-8")
        loops = {}
        for comment in re.findall(r"/\* LOOP .*?\*/", source, re.S):
            name, function, rest = re.match(r"/\* LOOP (\w+)(?: of (\w+))?\s*\n(.*)", comment, re.S).groups()
            loops[name] = (function or name, {key: value for key, value in fields(rest, LOOP_KEYS) if key})
        for comment, name in re.findall(r"(/\*(?:(?!\*/).)*\*/)\s*PROOF\((\w+)\)", source, re.S):
            proofs.append(Proof(file, name, comment, loops))
        assert len(re.findall(r"^PROOF\(", source, re.M)) == sum(p.file == file for p in proofs), file
    return proofs


def check_documentation(proofs, numbers):
    """Each proof has a bug to find and an entry in README.md. `numbers`: also compare how many there are."""
    text = (HERE / "README.md").read_text(encoding="utf-8")
    described, names = re.findall(r"^#### `(\w+)`$", text, re.M), [p.name for p in proofs]
    wrong = [f"{p.name} has no line `bug:`" for p in proofs if not p.bugs]
    wrong += [f"README.md does not describe {name}" for name in names if name not in described]
    wrong += [f"README.md describes {name}, which does not exist" for name in described if name not in names]
    bugs = sum(len(p.bugs) for p in proofs)
    for page in (HERE / "README.md", ROOT / "README.md", ROOT / "docs" / "wiki" / "Proofs.md") if numbers else ():
        for number, what in ((len(proofs), "proofs"), (bugs, "bugs")):
            for found in re.findall(rf"\b(\d+) {what}\b", page.read_text(encoding="utf-8")):
                if int(found) != number:
                    wrong.append(f"{page.relative_to(ROOT)} says {found} {what}, but there are {number}")
    return wrong


def run(command, timeout=None):
    return subprocess.run([str(c) for c in command], stdout=subprocess.PIPE, stderr=subprocess.STDOUT,
                          timeout=timeout, encoding="utf-8", errors="replace")


class Failed(Exception):
    pass


def must(command):
    result = run(command)
    if result.returncode != 0:
        lines = [x for x in result.stdout.splitlines() if x.strip() and not x.startswith("/")]
        raise Failed(" ".join(map(str, command)) + "\n" + "\n".join(lines[-12:]))
    return result.stdout


def loop_contracts(proof, program, work, tools):
    """The invariants are in the proof files, so the headers stay as they are."""
    symbols = re.findall(r"^Symbol\.+: (\S+)$", must([tools["goto-instrument"], "--show-symbol-table", program]), re.M)
    functions = []
    for name, loop in proof.loops:
        names = {}
        for symbol in symbols:
            if symbol.startswith(name + "::") and "$" not in symbol:
                names.setdefault(symbol.rsplit("::", 1)[1], symbol)
        words = set(re.findall(r"[A-Za-z_]\w*", " ".join(loop.values())))
        functions.append({name: [{
            "loop_id": "0", "invariants": loop["invariant"], "assigns": loop["assigns"],
            "decreases": loop["decreases"],
            "symbol_map": ";".join(f"{short},{full}" for short, full in names.items() if short in words)}]})
    path = work / "loops.json"
    path.write_text(json.dumps({"functions": functions}))
    return path


def prove(proof, headers, tools, limit, first_only=False):
    """Returns (seconds, number of checks, [failures]). first_only stops at the first failure."""
    start = time.time()
    with tempfile.TemporaryDirectory(prefix="proof_") as folder:
        work = Path(folder)
        entry, program = "proof_" + proof.name, work / "program.gb"
        include = [x for h in headers for x in ("-I", h)]
        include += ["-D", "LOOK_FOR_A_BUG"] if first_only else []
        warnings = must([tools["goto-cc"], "-Wall", "--function", entry, *include, "-I", HERE, "-o", program, proof.file])
        if "is not declared" in warnings:           # such a function would return anything
            raise Failed(warnings)
        for use in proof.uses:
            for real, model in STAND_INS[use].items():
                must([tools["goto-instrument"], "--replace-calls", f"{real}:{model}", program, program])
        if proof.loops:
            contracts = loop_contracts(proof, program, work, tools)
            must([tools["goto-instrument"], "--dfcc", entry, "--apply-loop-contracts",
                  "--loop-contracts-file", contracts, program, program])
        command = [tools["cbmc"], program, "--function", entry, *CHECKS, *SOLVERS[proof.solver], "--unwind", proof.unwind]
        command += ["--stop-on-fail"] if first_only else []
        try:
            output = run(command, limit).stdout
        except subprocess.TimeoutExpired:
            raise Failed(f"no answer after {limit} seconds") from None
    if first_only:
        violated = re.findall(r"^Violated property:\n.*\n  (.*)$", output, re.M)
        if not re.search(r"^VERIFICATION SUCCESSFUL$", output, re.M) and not violated:
            raise Failed("cbmc did not finish\n" + "\n".join(output.splitlines()[-12:]))
        return time.time() - start, 0, violated
    results = re.findall(r"^(\[.*?\].*): (SUCCESS|FAILURE|UNKNOWN|ERROR)$", output, re.M)
    if not re.search(r"^VERIFICATION (FAILED|SUCCESSFUL)$", output, re.M) or not results:
        raise Failed("cbmc did not finish\n" + "\n".join(output.splitlines()[-12:]))
    # The end of the proof must be reachable, or the assumptions contradict each other.
    end = [state for what, state in results if "END OF PROOF" in what]
    failures = [what for what, state in results if state != "SUCCESS" and "END OF PROOF" not in what]
    if "FAILURE" not in end:
        failures.append("the end of the proof is never reached")
    return time.time() - start, len(results) - len(end), failures


def copy_with_bug(bug, folder):
    header, old, new = bug
    for source in HEADERS:
        shutil.copytree(source, folder, dirs_exist_ok=True)
    path = Path(folder) / header
    text = path.read_text(encoding="utf-8")
    pattern = r"\s+".join(re.escape(word) for word in old.split())
    found = len(re.findall(pattern, text))
    if found != 1:
        raise Failed(f"{header} contains `{old}` {found} times instead of once")
    path.write_text(re.sub(pattern, lambda _: new, text), encoding="utf-8")
    return [Path(folder)]


def find_tools(folder):
    tools, path = {}, os.environ.get("PATH", "")
    if folder:
        path = os.pathsep.join([str(Path(folder).resolve() / "bin"), str(Path(folder).resolve()), path])
        os.environ["PATH"] = path                   # cbmc starts bitwuzla itself
    for name in ("cbmc", "goto-cc", "goto-instrument", "bitwuzla"):
        tools[name] = shutil.which(name, path=path)
        if not tools[name]:
            sys.exit(f"{name} was not found. See proofs/README.md.")
    version = run([tools["cbmc"], "--version"]).stdout
    if int(version.split(".")[0]) < 6:
        sys.exit(f"cbmc {version.strip()} is too old; version 6 is needed. See proofs/README.md.")
    return tools


def main():
    parser = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    parser.add_argument("names", nargs="*", help="files without .c, or proofs")
    parser.add_argument("--bugs", action="store_true", help="check that the proofs find bugs")
    parser.add_argument("--list", action="store_true", help="show what is proved")
    parser.add_argument("--tools", help="the folder with cbmc and bitwuzla")
    parser.add_argument("--limit", type=int, default=300, help="seconds for one proof (300)")
    parser.add_argument("-j", type=int, default=os.cpu_count() or 2, help="how many at the same time")
    args = parser.parse_args()

    proofs = read_proofs()
    wrong = check_documentation(proofs, numbers=not args.names and not args.list)
    if wrong:
        sys.exit("\n".join(wrong))
    known = {p.name for p in proofs} | {p.file.stem for p in proofs}
    for name in args.names:
        if name not in known:
            sys.exit(f"there is no proof {name}")
    if args.names:
        proofs = [p for p in proofs if p.name in args.names or p.file.stem in args.names]
    if args.list:
        for p in proofs:
            print(f"{p.file.stem}/{p.name}: {p.text}")
        return 0
    tools = find_tools(args.tools)

    def normal(proof):
        seconds, checks, failures = prove(proof, HEADERS, tools, args.limit)
        return not failures, f"{seconds:5.0f} s  {checks:4} checks  {proof.name}", failures

    def buggy(proof, bug):
        with tempfile.TemporaryDirectory(prefix="bug_") as folder:
            seconds, _, failures = prove(proof, copy_with_bug(bug, folder), tools, args.limit, first_only=True)
        what = f"{proof.name}: {bug[0]}: {bug[1]} => {bug[2]}"
        if failures:
            what += f"\n                found by: {failures[0]}"
        return bool(failures), f"{seconds:5.0f} s  {what}", [] if failures else ["the proof did not find this bug"]

    jobs = [(buggy, p, bug) for p in proofs for bug in p.bugs] if args.bugs else [(normal, p) for p in proofs]
    bad, start = 0, time.time()
    with concurrent.futures.ThreadPoolExecutor(args.j) as pool:
        running = {pool.submit(*job): job for job in jobs}
        for done in concurrent.futures.as_completed(running):
            try:
                good, line, details = done.result()
            except Failed as error:
                good, line, details = False, f"{running[done][1].name}", str(error).splitlines()
            bad += not good
            print(("ok  " if good else "BAD ") + line, *("       " + d for d in details[:12]), sep="\n", flush=True)
    word = "bugs found" if args.bugs else "proved"
    print(f"\n{len(jobs) - bad} of {len(jobs)} {word} in {time.time() - start:.0f} s")
    return 1 if bad else 0


if __name__ == "__main__":
    sys.exit(main())
