"""Tier 3: what only the whole project shows."""
from __future__ import annotations

import os
import re
import shutil
import subprocess
import tempfile
from contextlib import contextmanager
from pathlib import Path
from typing import Hashable, Iterable

from . import Project, rule
from .source import File, Function
from .tier1 import header_version
from .tier2 import public_symbols


def cycles(graph: dict[Hashable, Iterable[Hashable]]) -> list[list[Hashable]]:
    """Tarjan: the groups of nodes that can reach each other. Without recursion, so
    that long chains of calls are no problem."""
    index: dict[Hashable, int] = {}
    low: dict[Hashable, int] = {}
    stack: list[Hashable] = []
    on_stack: set[Hashable] = set()
    found = []
    for root in graph:
        if root in index:
            continue
        work = [(root, iter(graph[root]))]
        index[root] = low[root] = len(index)
        stack.append(root)
        on_stack.add(root)
        while work:
            node, edges = work[-1]
            for to in edges:
                if to not in index:
                    index[to] = low[to] = len(index)
                    stack.append(to)
                    on_stack.add(to)
                    work.append((to, iter(graph.get(to, ()))))
                    break
                if to in on_stack:
                    low[node] = min(low[node], index[to])
            else:
                work.pop()
                if work:
                    low[work[-1][0]] = min(low[work[-1][0]], low[node])
                if low[node] == index[node]:
                    group = []
                    while not group or group[-1] != node:
                        group.append(stack.pop())
                        on_stack.discard(group[-1])
                    if len(group) > 1 or node in graph.get(node, ()):
                        found.append(group[::-1])
    return found


def shortest_cycle(graph: dict, group: list) -> list:
    """The shortest way from the first node of the group back to it."""
    start, members = group[0], set(group)
    paths = [[start]]
    seen = {start}
    while paths:
        path = paths.pop(0)
        for to in graph.get(path[-1], ()):
            if to == start:
                return path + [start]
            if to in members and to not in seen:
                seen.add(to)
                paths.append(path + [to])
    return group


# ---- functions ---------------------------------------------------------------

def all_functions(project: Project) -> list[Function]:
    return [f for file in project.files for f in file.functions]


def call_graph(project: Project) -> dict[int, list[int]]:
    """Function -> functions that it calls, as positions in all_functions()."""
    functions = all_functions(project)
    by_name: dict[str, list[int]] = {}
    for n, f in enumerate(functions):
        by_name.setdefault(f.name, []).append(n)
    graph: dict[int, list[int]] = {}
    for n, f in enumerate(functions):
        targets = []
        variables = {v.name for v in f.params} | {v.name for v in f.file.variables(f)}
        for name, _ in f.file.calls(f.start, f.end):
            if name in variables:
                continue                                       # a function pointer
            candidates = by_name.get(name, [])
            own = [c for c in candidates if functions[c].file is f.file]
            visible = own or [c for c in candidates if functions[c].file.is_header or not functions[c].static]
            targets += visible[:1]
        graph[n] = list(dict.fromkeys(targets))
    return graph


@rule("recursion", 3, "note", "Functions that call themselves, directly or through others.")
def _recursion(project: Project):
    functions, graph = all_functions(project), call_graph(project)
    for group in cycles(graph):
        way = shortest_cycle(graph, sorted(group))
        first = functions[way[0]]
        names = " -> ".join(functions[n].name for n in way)
        text = f"{first.name} calls itself" if len(way) == 2 else f"recursion: {names}"
        yield first.file, first.offset, f"{text}. Is its depth limited?"


# ---- includes ----------------------------------------------------------------

def include_graph(project: Project) -> dict[File, dict[File, int]]:
    """File -> files that it includes, with the offset of the #include."""
    by_path = {os.path.normcase(f.path.resolve()): f for f in project.files}
    by_name: dict[str, list[File]] = {}
    for f in project.files:
        by_name.setdefault(f.path.name, []).append(f)
    graph: dict[File, dict[File, int]] = {}
    for file in project.files:
        graph[file] = {}
        for name, offset in file.includes:
            target = by_path.get(os.path.normcase((file.path.parent / name).resolve()))
            if target is None:
                end = Path(name).parts
                same = [f for f in by_name.get(Path(name).name, ()) if f.path.parts[-len(end):] == end]
                target = same[0] if len(same) == 1 else None
            if target is not None:
                graph[file].setdefault(target, offset)
    return graph


@rule("include-cycle", 3, "warning", "Headers that include each other, and the best place to break the circle.")
def _include_cycle(project: Project):
    graph = include_graph(project)
    for group in cycles(graph):
        way = shortest_cycle(graph, sorted(group, key=lambda f: str(f.path)))
        # The easiest #include to get rid of is the one of which the least is used.
        edges = []
        for a, b in zip(way, way[1:]):
            words = {t.text for t in a.code if t.kind == "id"} | {
                t.text for d in a.directives for t in d.tokens if t.kind == "id" and d.name != "include"}
            edges.append((len(words & public_symbols(b).keys()), a, b))
        used, a, b = min(edges, key=lambda e: e[0])
        names = " -> ".join(f.path.name for f in way)
        advice = f"{a.path.name} uses nothing from {b.path.name}" if used == 0 else \
            f"{a.path.name} uses {used} name{'s' * (used > 1)} from {b.path.name}; a forward declaration may be enough"
        yield a, graph[a][b], f"{names}. Break the circle here: {advice}"


def dot(project: Project) -> str:
    """The include graph for Graphviz."""
    lines = ["digraph includes {", "    rankdir=LR;", "    node [shape=box, fontname=\"sans-serif\"];"]
    for file, targets in include_graph(project).items():
        lines.append(f'    "{file.path.as_posix()}";')
        lines += [f'    "{file.path.as_posix()}" -> "{t.path.as_posix()}";' for t in targets]
    return "\n".join(lines + ["}"]) + "\n"


# ---- struct layouts ----------------------------------------------------------

Layout = list[tuple[str, int, int]]          # (member, size, offset); the struct itself has no name


@contextmanager
def temporary_folder():
    """Like tempfile.TemporaryDirectory, but it does not fail if Windows still holds a
    program that has just ended."""
    folder = Path(tempfile.mkdtemp(prefix="sc_check_"))
    try:
        yield folder
    finally:
        shutil.rmtree(folder, ignore_errors=True)


def _layouts(file: File, names: set[str], compiler: str, folders: list[Path],
             quoted: list[Path]) -> dict[str, Layout]:
    """Let the compiler tell the sizes and offsets of the structs that exist on this system.
    The folders in `quoted` are only for #include "...", so they cannot hide a system header."""
    include = f'#include "{file.path.resolve().as_posix()}"'
    with temporary_folder() as folder:
        source, program = folder / "layout.c", folder / "layout.exe"

        def run(*command: str) -> str:
            result = subprocess.run(command, capture_output=True, text=True, timeout=120)
            if result.returncode:
                raise RuntimeError(f"{compiler} cannot compile {file.path}: {result.stderr.strip()[:500]}")
            return result.stdout

        command = [compiler, "-std=gnu11", "-w", *(a for f in quoted for a in ("-iquote", str(f))),
                   *(f"-I{f}" for f in folders), str(source)]
        source.write_text(include + "\n", encoding="utf-8")
        structs = File(source, run(*command, "-E")).structs        # without members behind an #if that is false
        lines = ["#include <stddef.h>", "#include <stdio.h>", include, "int main(void) {"]
        for s in structs:
            if s.name not in names:
                continue
            lines.append(f'    printf("{s.name}||%lu|0\\n", (unsigned long)sizeof({s.name}));')
            for m in s.members:
                size = "0" if m == s.open_array else f"sizeof((({s.name}*)0)->{m})"
                lines.append(f'    printf("{s.name}|{m}|%lu|%lu\\n", (unsigned long){size}, '
                             f'(unsigned long)offsetof({s.name}, {m}));')
        source.write_text("\n".join(lines + ["    return 0;", "}"]), encoding="utf-8")
        run(*command, "-o", str(program))
        output = run(str(program))
    found: dict[str, Layout] = {}
    for line in output.splitlines():
        name, member, size, offset = line.split("|")
        found.setdefault(name, []).append((member, int(size), int(offset)))
    return found


@rule("abi-break", 3, "error", "Structs whose layout changed without a new MAJOR version. (needs --baseline, --cc)")
def _abi_break(project: Project):
    options = project.options
    if not options.baseline or not options.compiler:
        return
    old_files = {f.path.name: f for f in options.baseline}
    for file in project.headers:
        old = old_files.get(file.path.name)
        if not old:
            continue
        was, now = (next(iter(header_version(f)[2].values()), (0, 0, 0)) for f in (old, file))
        if now[0] > was[0]:
            continue
        names = {s.name for s in old.structs if not re.search(r"(^|\s)_", s.name)} & {s.name for s in file.structs}
        if not names:
            continue
        before, after = (_layouts(f, names, options.compiler, [f.path.parent, *options.include_dirs],
                                  list(dict.fromkeys(h.path.parent for h in version)))
                         for f, version in ((old, options.baseline), (file, project.headers)))
        for s in file.structs:
            changes = _differences(before[s.name], after[s.name]) if s.name in before and s.name in after else []
            if changes:
                yield file, s.offset, f"{s.name}: {'; '.join(changes)}. Programs built with the old header break"


def _differences(was: Layout, now: Layout) -> list[str]:
    old, new = ({m: (size, offset) for m, size, offset in layout} for layout in (was, now))
    changes = []
    if old[""][0] != new[""][0]:
        changes.append(f"size {old[''][0]} -> {new[''][0]}")
    for member, (size, offset) in old.items():
        if member and member not in new:
            changes.append(f"{member} is gone")
        elif member and new[member][1] != offset:
            changes.append(f"{member} moved from {offset} to {new[member][1]}")
        elif member and new[member][0] != size:
            changes.append(f"{member} has {new[member][0]} bytes, not {size}")
    return changes
