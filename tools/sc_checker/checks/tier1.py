"""Tier 1: what tokens and preprocessor lines show."""
from __future__ import annotations

import re

from . import Project, rule
from .source import File

# Macros that are defined for the system's headers or the compiler.
CONFIGURATION = re.compile(
    r"_?_?[A-Z_]*(SOURCE|SECURE_NO_\w+|NONSTDC_NO_\w+)|WIN32_LEAN_AND_MEAN|NOMINMAX|UNICODE|_UNICODE|"
    r"_?WIN32_WINNT|__STDC_\w+|__USE_\w+|_FILE_OFFSET_BITS")


def double_semicolons(file: File) -> list[int]:
    """Offsets of semicolons that can be deleted."""
    found, code = [], file.code
    in_for = set()
    for i, t in enumerate(code):
        if t.kind == "id" and t.text == "for" and i + 1 < len(code) and code[i + 1].text == "(":
            in_for.update(range(i + 1, file.partner.get(i + 1, i + 1)))
        elif t.text == ";" and i and code[i - 1].text == ";" and i not in in_for:
            found.append(t.offset)
    return found


@rule("double-semicolon", 1, "warning", "Two semicolons in a row. --fix deletes the second one.")
def _double_semicolon(project: Project):
    for file in project.files:
        for offset in double_semicolons(file):
            yield file, offset, "the second semicolon does nothing"


@rule("todo", 1, "note", "TODO, FIXME and HACK comments.")
def _todo(project: Project):
    for file in project.files:
        for comment in file.comments:
            for m in re.finditer(r"\b(TODO|FIXME|HACK)\b[ \t]*(?:\([^)\n]*\))?:?[ \t]*([^\n]*)", comment.text):
                text = m[2].replace("*/", "").strip()
                yield file, comment.offset + m.start(), f"{m[1]}: {text}" if text else m[1]


@rule("header-guard", 1, "warning", "A header without an include guard, or with one that does not work.")
def _header_guard(project: Project):
    for file in project.headers:
        lines = file.directives
        if file.path.suffix == ".inc" or any(d.name == "pragma" and d.text == "once" for d in lines):
            continue
        first = lines[0] if lines else None
        if first and first.name == "if" and first.text.replace(" ", "").startswith("!defined"):
            tested = [t.text for t in first.tokens if t.kind == "id" and t.text != "defined"][0]
        elif first and first.name == "ifndef" and first.tokens:
            tested = first.tokens[0].text
        else:
            yield file, 0, "no include guard: including the header twice defines everything twice"
            continue
        second = lines[1] if len(lines) > 1 else None
        if not second or second.name != "define" or not second.tokens or second.tokens[0].text != tested:
            defined = f"{second.tokens[0].text} is defined" if second and second.name == "define" and second.tokens \
                else "it is never defined"
            yield file, first.offset, f"the include guard tests {tested}, but {defined}", "error"


@rule("log-not-closed", 1, "warning", "sc_log_init() in a file that never calls sc_log_close().")
def _log_not_closed(project: Project):
    for file in project.files:
        names = {t.text for t in file.code if t.kind == "id"}
        if not names & {"sc_log_init", "log_init"} or names & {"sc_log_close", "log_close"}:
            continue
        own = {f.name for f in file.functions}
        for name, i in file.calls(0, len(file.code)):
            if name in ("sc_log_init", "log_init") and name not in own:
                yield (file, file.code[i].offset,
                       "the log is opened here, but this file never calls sc_log_close()")
                break


@rule("macro-depth", 1, "note", "Macros that use macros that use macros... (--max-macro-depth, 3 by default)")
def _macro_depth(project: Project):
    macros = {m.name: m for f in project.files for m in f.macros}
    depths: dict[str, int] = {}

    def depth(name: str, path: tuple[str, ...]) -> int:
        if name in path:
            return 0                                    # the preprocessor stops here, too
        if name not in depths:
            own = set(macros[name].params or ())
            used = {t.text for t in macros[name].body if t.kind == "id"} - own - {name}
            value = 1 + max((depth(u, path + (name,)) for u in used if u in macros), default=0)
            if path:
                return depths.setdefault(name, value)
            depths[name] = value
        return depths[name]

    limit = project.options.max_macro_depth
    for file in project.files:
        for m in file.macros:
            n = depth(m.name, ())
            if n > limit:
                yield file, m.offset, f"{m.name} expands through {n} levels of macros, more than {limit}"


@rule("unused-define", 1, "warning", "A macro that nothing uses. In headers, only names that begin with _.")
def _unused_define(project: Project):
    everywhere: dict[str, set[File]] = {}
    for file in project.files:
        for t in file.code:
            if t.kind == "id":
                everywhere.setdefault(t.text, set()).add(file)
        for d in file.directives:
            defined = d.tokens[0] if d.name == "define" and d.tokens else None
            for t in d.tokens:
                if t.kind == "id" and t is not defined and d.name not in ("undef", "include", "error", "pragma"):
                    everywhere.setdefault(t.text, set()).add(file)
    names = {f.path.name for f in project.files}
    for file in project.files:
        for m in file.macros:
            if CONFIGURATION.fullmatch(m.name) or (file.is_header and not m.name.startswith("_")):
                continue
            # A macro in front of an #include can be meant for that header.
            later = [n for n, offset in file.includes if offset > m.offset]
            unknown = any(n.replace("\\", "/").split("/")[-1] not in names for n in later)
            users = everywhere.get(m.name, set())
            if not (users if file.is_header or later else users & {file}) and not unknown:
                yield file, m.offset, f"nothing uses the macro {m.name}"


def header_version(file: File) -> tuple[str | None, int, dict[str, tuple[int, ...]]]:
    """The version in the comment, where it is, and the macros: {"SC_LOG": (1, 2, 0)}"""
    text, offset = None, 0
    for c in file.comments:
        m = re.search(r"@sc_version\s+(\S+)", c.text)
        if m:
            text, offset = m[1], c.offset + m.start()
            break
    parts: dict[str, dict[str, int]] = {}
    for m in file.macros:
        found = re.fullmatch(r"(\w+?)_VERSION_(MAJOR|MINOR|PATCH)", m.name)
        if found and len(m.body) == 1 and m.body[0].text.isdigit():
            parts.setdefault(found[1], {})[found[2]] = int(m.body[0].text)
    return text, offset, {name: tuple(p.get(k, -1) for k in ("MAJOR", "MINOR", "PATCH"))
                          for name, p in parts.items()}


def _library_headers(project: Project):
    return [f for f in project.headers if f.path.name.startswith("sc_") and f.path.parent.name == "include"]


@rule("version-tag", 1, "warning", "A header sc_*.h in an include folder without @sc_version or version macros.")
def _version_tag(project: Project):
    for file in _library_headers(project):
        text, offset, macros = header_version(file)
        if text is None:
            yield file, 0, "no @sc_version x.y.z in a comment"
        elif not re.fullmatch(r"\d+\.\d+\.\d+", text):
            yield file, offset, f'"{text}" is not a version such as 1.2.0', "error"
        if not macros:
            wanted = file.path.stem.upper() if file.path.stem != "sc_version" else "SC"
            yield file, 0, f"no {wanted}_VERSION_MAJOR, _MINOR and _PATCH"


@rule("version-mismatch", 1, "error", "@sc_version and the version macros of a header that do not agree.")
def _version_mismatch(project: Project):
    for file in project.headers:
        text, offset, macros = header_version(file)
        for name, numbers in macros.items():
            if -1 in numbers and text:
                yield file, offset, f"{name}_VERSION_MAJOR, _MINOR and _PATCH are not all defined"
            elif -1 not in numbers and text and re.fullmatch(r"\d+\.\d+\.\d+", text) and text != ".".join(map(str, numbers)):
                yield (file, offset, f"@sc_version is {text}, but the {name}_VERSION macros say "
                                     f"{'.'.join(map(str, numbers))}")
        for m in file.macros:                           # #define SC_LOG_VERSION SC_MAKE_VERSION(1, 2, 0)
            body = [t.text for t in m.body]
            found = re.fullmatch(r"(\w+)_VERSION", m.name)
            if found and body[:1] == ["SC_MAKE_VERSION"] and all(x.isdigit() for x in body[2:7:2]):
                made = tuple(int(x) for x in body[2:7:2])
                if made != macros.get(found[1], made):
                    yield file, m.offset, f"{m.name} does not agree with {found[1]}_VERSION_MAJOR, _MINOR and _PATCH"
