"""The checks of sc_checker. Each rule is a function that yields findings."""
from __future__ import annotations

from dataclasses import dataclass, field
from pathlib import Path
from typing import Callable, Iterable

from .source import File

SEVERITIES = ("note", "warning", "error")


@dataclass
class Finding:
    rule: str
    severity: str
    path: Path
    line: int
    column: int
    message: str


@dataclass
class Options:
    max_macro_depth: int = 3
    max_function_lines: int = 100
    include_dirs: list[Path] = field(default_factory=list)
    baseline: list[File] = field(default_factory=list)      # older headers to compare with
    compiler: str | None = None


@dataclass
class Project:
    files: list[File]
    options: Options

    @property
    def headers(self) -> list[File]:
        return [f for f in self.files if f.is_header]


@dataclass
class Rule:
    name: str
    tier: int
    severity: str
    summary: str
    run: Callable[[Project], Iterable[tuple]]

    def findings(self, project: Project) -> list[Finding]:
        """A rule yields (file, offset, message) or (file, offset, message, severity)."""
        found = []
        for file, offset, message, *severity in self.run(project):
            line, column = file.position(offset)
            ignored = file.ignored.get(line, ())
            if self.name not in ignored and "*" not in ignored:
                found.append(Finding(self.name, severity[0] if severity else self.severity,
                                     file.path, line, column, message))
        return found


RULES: dict[str, Rule] = {}


def rule(name: str, tier: int, severity: str, summary: str):
    def add(function):
        RULES[name] = Rule(name, tier, severity, summary, function)
        return function
    return add


from . import tier1, tier2, tier3  # noqa: E402,F401  (they fill RULES)
