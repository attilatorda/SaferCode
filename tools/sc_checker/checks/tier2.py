"""Tier 2: what functions, variables and declarations show."""
from __future__ import annotations

import re

from . import Project, rule
from .source import KEYWORDS, File, Function, Token, Variable
from .tier1 import header_version

RAW = {
    "malloc": "ALLOC or NEW", "calloc": "CALLOC or NEW_ARRAY", "realloc": "REALLOC", "free": "FREE",
    "strdup": "sc_cstr_concat", "strndup": "sc_cstr_from_view", "_strdup": "sc_cstr_concat",
}
ALLOCATORS = frozenset(
    "NEW NEW_ARRAY ALLOC CALLOC REALLOC SC_ALLOC SC_CALLOC SC_REALLOC SC_RC_NEW SC_RC_ALLOC SC_OBJ_NEW "
    "SC_CTX_ALLOC SC_CTX_CALLOC SC_ALLOC_FROM SC_ALLOC_OUTER sc_arena_alloc sc_pool_alloc "
    "sc_cstr_concat sc_cstr_from_view sc_string_new sc_sb_finish malloc calloc realloc strdup".split())
# Functions that use a pointer right away, without looking whether it is NULL.
DEREFERENCES = frozenset(
    "memcpy memmove memset memcmp strcpy strncpy strcat strncat strlen strcmp strncmp strchr strstr sprintf "
    "snprintf vsnprintf fread fwrite fgets puts fputs".split())
# Functions that use a file, but neither close nor keep it.
STDIO = frozenset(
    "fread fwrite fgets fputs fprintf vfprintf fputc fgetc putc getc fscanf fseek ftell rewind feof ferror "
    "clearerr fflush setvbuf fileno _fileno".split())
TESTS = re.compile(r"assert|(SC_)?CHECK\w*|ASSERT\w*|EXPECT\w*|REQUIRE\w*")


def _functions(project: Project):
    for file in project.files:
        for function in file.functions:
            yield file, function


def _same(code: list[Token], i: int, what: list[str]) -> bool:
    return [t.text for t in code[i:i + len(what)]] == what


# ---- raw C functions ---------------------------------------------------------

@rule("raw-alloc", 2, "warning", "malloc, calloc, realloc, strdup or free instead of SaferCode's macros.")
def _raw_alloc(project: Project):
    for file, function in _functions(project):
        for name, i in file.calls(function.start, function.end):
            if name in RAW:
                yield file, file.code[i].offset, f"{name}() is not checked by SaferCode: use {RAW[name]}"


@rule("raw-fopen", 2, "warning", "A file that a return leaves open. AUTO_FILE or SC_SCOPE would close it.")
def _raw_fopen(project: Project):
    for file, function in _functions(project):
        code = file.code
        local = {v.name: v.type.split() for v in file.variables(function)}
        for name, i in file.calls(function.start, function.end):
            variable = code[i - 2].text
            if name not in ("fopen", "tmpfile", "fdopen", "popen") or code[i - 1].text != "=" \
                    or code[i - 3].text in ("->", ".") or "AUTO_FILE" in local.get(variable, ["AUTO_FILE"]):
                continue
            leak = _return_without_close(file, function, i, variable)
            if leak is not None:
                where = f"the return in line {file.line(code[leak].offset)} leaves it open" \
                    if leak < function.end else "nothing closes it"
                yield file, code[i].offset, f"{variable}: {where}. Use AUTO_FILE or SC_SCOPE"


def _return_without_close(file: File, function: Function, opened: int, variable: str) -> int | None:
    """The first return after fopen() that comes before anything that could close the file."""
    code = file.code
    for i in range(opened, function.end):
        t = code[i].text
        if t == "goto":
            return None                                 # to a place that closes it, we hope
        if t == "return":
            end = next(n for n in range(i, function.end + 1) if code[n].text == ";" or n == function.end)
            if any(x.text == variable for x in code[i:end]):
                return None                             # the caller has it now, or it is closed here
            if not _behind_a_test_of(file, function, i, variable):
                return i
        elif code[i - 1].text == "=" and t == variable and code[i + 1].text in (";", ","):
            return None                                 # stored somewhere else
        elif code[i].kind == "id" and code[i + 1].text == "(" and t not in STDIO and t not in KEYWORDS \
                and not TESTS.fullmatch(t) and any([x.text for x in a] == [variable] for a in file.arguments(i + 1)):
            return None                                 # fclose(), or a function that may keep it
    return function.end


def _behind_a_test_of(file: File, function: Function, i: int, name: str) -> bool:
    """Is this statement in the body of an if (!name) or something like it?"""
    code = file.code
    for at in range(function.start, i):
        if code[at].text == "if" and code[at + 1].text == "(":
            body = file.partner.get(at + 1, at + 1) + 1
            if body > i or not any(t.text == name for t in code[at:body]):
                continue
            end = file.partner.get(body, body) if code[body].text == "{" else \
                next((n for n in range(body, function.end) if code[n].text == ";"), body)
            if body <= i <= end:
                return True
    return False


# ---- results that can be NULL ------------------------------------------------

def _target(file: File, equals: int, start: int) -> list[str]:
    """What is assigned to: x, p->x, a[i].x, *x or (*x).y"""
    code, i = file.code, equals - 1
    while i > start:
        while code[i].text == "]" and i in file.partner:
            i = file.partner[i] - 1
        if code[i].text == ")" and i in file.partner:
            i = file.partner[i]
        if code[i - 1].text not in ("->", "."):
            break
        i -= 2
    if code[i - 1].text == "*" and code[i - 2].text in (";", "{", "}", ")"):
        i -= 1
    return [t.text for t in code[i:equals]]


def _condition_of(file: File, i: int, start: int) -> bool:
    """Is this token in the parentheses of an if, a while, or an assertion?"""
    for name, at in reversed(file.calls(start, i) + [
            (t.text, n) for n, t in enumerate(file.code[start:i], start) if t.text in ("if", "while", "for")]):
        end = file.partner.get(at + 1, at)
        if at + 1 < i < end and (name in ("if", "while", "for") or TESTS.fullmatch(name)):
            return True
    return False


def _first_use_is_unchecked(file: File, function: Function, after: int, target: list[str]) -> Token | None:
    """Follow the pointer to the place where it is tested or used."""
    code, n, i = file.code, len(target), after
    while i < function.end:
        if code[i].text != target[0] or not _same(code, i, target) or code[i - 1].text in ("->", "."):
            i += 1
            continue
        before, following, outer = code[i - 1], code[i + n], 1
        while before.text == "(" and following.text == ")" and code[i - outer - 1].kind != "id":      # (*x)->y
            outer += 1
            before, following = code[i - outer], code[i + n + outer - 1]
        if following.text in ("->", "["):
            return code[i]
        factor = code[i - outer - 1]
        if before.text == "*" and not (factor.kind in ("id", "num") or factor.text in (")", "]")):
            return code[i]
        if following.text == "=" or before.text in ("!", "&&", "||", "?", "return") \
                or following.text in ("&&", "||", "==", "!=", "?"):
            return None
        call = next((name for name, at in reversed(file.calls(function.start, i))
                     if at + 1 < i < file.partner.get(at + 1, at)), None)
        if call in DEREFERENCES:
            return code[i]
        if call not in ("FREE", "SC_FREE", "free") or following.text != ")":
            return None                         # tested, or handed to something that may test it
        i += n
    return None


@rule("unchecked-alloc", 2, "warning", "Memory that is used before a test for NULL.")
def _unchecked_alloc(project: Project):
    for file, function in _functions(project):
        code = file.code
        for name, i in file.calls(function.start, function.end):
            if name not in ALLOCATORS:
                continue
            close = file.partner.get(i + 1, i + 1)
            if code[close + 1].text == "->":
                yield file, code[i].offset, f"the result of {name} is used without a test for NULL"
                continue
            at = i - 1
            if code[at].text == ")" and at in file.partner:                # a cast
                at = file.partner[at] - 1
            after = close + 1
            while code[after].text == ")":                                 # (p = malloc(n)) != NULL
                after += 1
            if code[at].text != "=" or code[after].text in ("==", "!=", "&&", "||", "?") \
                    or _condition_of(file, i, function.start):
                continue
            target = _target(file, at, function.start)
            use = _first_use_is_unchecked(file, function, close + 1, target)
            if use:
                yield (file, use.offset, f"{''.join(target)} can be NULL: nothing tests the result of {name} "
                                         f"in line {file.line(code[i].offset)}")


# ---- reference trackers ------------------------------------------------------

@rule("reftracker-balance", 2, "warning", "A local pointer that stays registered when the function ends.")
def _reftracker_balance(project: Project):
    for file, function in _functions(project):
        code, added, removed = file.code, {}, set()
        local = {v.name for v in file.variables(function) if "static" not in v.type.split()}
        for name, i in file.calls(function.start, function.end):
            arguments = file.arguments(i + 1)
            if name == "sc_reftracker_free" and arguments:
                removed.add("".join(t.text for t in arguments[0]))
            if name not in ("sc_reftracker_add", "sc_reftracker_remove") or len(arguments) != 2 \
                    or not arguments[1]:
                continue
            tracker = "".join(t.text for t in arguments[0])
            variable = arguments[1][-1].text
            if name == "sc_reftracker_remove":
                removed.add((tracker, variable))
            elif variable in local and len(arguments[1]) > 1 and arguments[1][-2].text == "&":
                added[(tracker, variable)] = i
        for (tracker, variable), i in added.items():
            if (tracker, variable) not in removed and tracker not in removed:
                yield (file, code[i].offset, f"{variable} ends with this function, but {tracker.lstrip('&')} will "
                                             "still write to it: call sc_reftracker_remove()")


# ---- functions ---------------------------------------------------------------

@rule("function-length", 2, "note", "Long functions. (--max-function-lines, 100 by default)")
def _function_length(project: Project):
    for file, function in _functions(project):
        lines = file.line(file.code[function.end].offset) - file.line(function.offset) + 1
        if lines > project.options.max_function_lines:
            yield file, function.offset, f"{function.name} has {lines} lines"


@rule("string-signature", 2, "note", "A header whose functions take text as SC_String* here and as char* there.")
def _string_signature(project: Project):
    for file in project.headers:
        objects, pointers = [], []
        for function in file.functions + _declarations(file):
            if function.name.startswith("_"):
                continue
            types = [p.type.replace("const ", "").strip() for p in function.params if p.array is None]
            if "SC_String *" in types:
                objects.append(function)
            elif "char *" in types and "SC_String" not in function.returns:
                pointers.append(function)
        if objects and pointers and file.path.name != "sc_string.h":
            rare, name = (objects, "SC_String*") if len(objects) <= len(pointers) else (pointers, "char*")
            other = "char*" if name == "SC_String*" else "SC_String*"
            for function in rare:
                yield file, function.offset, f"{function.name} takes {name}, but most functions here take {other}"


def _declarations(file: File) -> list[Function]:
    """Prototypes: type name(...);"""
    found, code = [], file.code
    depths = file._depths
    for i, t in enumerate(code):
        if t.kind != "id" or t.text in KEYWORDS or depths[i] or i + 1 >= len(code) or code[i + 1].text != "(" or i == 0:
            continue
        close = file.partner.get(i + 1)
        if close is None or close + 1 >= len(code) or code[close + 1].text != ";":
            continue
        if code[i - 1].kind != "id" and code[i - 1].text != "*":
            continue
        params = [v for v in (File._variable(p, i) for p in file.arguments(i + 1)) if v]
        found.append(Function(t.text, False, params, i, i, t.offset, code[i - 1].text, file))
    return found


# ---- units -------------------------------------------------------------------

@rule("mixed-units", 2, "error", "Arithmetic with the .value of two different units of sc_units.h.")
def _mixed_units(project: Project):
    units = set()
    for file in project.files:
        for name, i in file.calls(0, len(file.code)):
            if name == "SC_UNIT_DEFINE" and file.arguments(i + 1):
                units.add(file.arguments(i + 1)[0][0].text)
    for file, function in _functions(project):
        code = file.code
        types = {v.name: v.type.replace("const", "").strip()
                 for v in function.params + file.variables(function)}
        for i in range(function.start, function.end - 6):
            a, dot, value, operator, b = code[i:i + 5]
            if (dot.text, value.text, code[i + 5].text, code[i + 6].text) != (".", "value", ".", "value"):
                continue
            if {code[i - 1].text, code[i + 7].text} & {"*", "/", "%", ".", "->"}:
                continue                                # a.value / b.value + c.value
            first, second = types.get(a.text), types.get(b.text)
            if operator.text in ("+", "-", "<", ">", "<=", ">=", "==", "!=", "=", "+=", "-=") \
                    and first != second and first in units and second in units:
                yield file, a.offset, f"{a.text} is in {first}, but {b.text} is in {second}"


# ---- arrays ------------------------------------------------------------------

@rule("unchecked-index", 2, "warning", "An array index outside of the array, or one that nothing has checked.")
def _unchecked_index(project: Project):
    sizes = {}
    for file in project.files:
        for m in file.macros:
            if m.params is None and len(m.body) == 1:
                sizes[m.name] = _number(m.body)
    for file, function in _functions(project):
        code = file.code
        arrays: dict[str, Variable] = {v.name: v for v in file.variables(function) if v.array}
        params = {p.name for p in function.params if "*" not in p.type and p.array is None}
        for i in range(function.start + 1, function.end - 3):
            if code[i].text not in arrays or code[i + 1].text != "[" or code[i - 1].text in ("->", ".", "*"):
                continue
            array = arrays[code[i].text]
            if array.index == i or i < array.index:
                continue
            index = code[i + 2:file.partner.get(i + 1, i + 2)]
            size = _number(array.array) if array.array else None
            if size is None and len(array.array) == 1:
                size = sizes.get(array.array[0].text)
            n = _number(index)
            # &a[4] is allowed for an array of 4: it is only the end
            limit = size + 1 if size is not None and code[i - 1].text == "&" else size
            if n is not None and limit is not None and n >= limit:
                yield file, code[i].offset, f"{array.name}[{n}] is outside: the array has {size} elements", "error"
            elif len(index) == 1 and index[0].text in params and not _is_compared(
                    code, function.start, i, index[0].text):
                yield (file, code[i].offset, f"{array.name}[{index[0].text}]: nothing checks the parameter "
                                             f"{index[0].text}. Use GETS, WRITES or SC_AT")


def _number(tokens: list[Token]) -> int | None:
    if len(tokens) != 1 or tokens[0].kind != "num":
        return None
    try:
        return int(re.sub(r"[uUlL]+$", "", tokens[0].text), 0)
    except ValueError:
        return None


def _is_compared(code: list[Token], start: int, end: int, name: str) -> bool:
    for i in range(start, end):
        if code[i].text == name and code[i].kind == "id" and (
                {code[i - 1].text, code[i + 1].text} & {"<", ">", "<=", ">=", "==", "!=", "%", "&", "=", "switch"}
                or code[i - 2].text == "switch" or TESTS.fullmatch(code[i - 2].text)):
            return True
    return False


# ---- versions ----------------------------------------------------------------

@rule("version-requirement", 2, "error", "SC_REQUIRE_VERSION for something newer than the header that is found.")
def _version_requirement(project: Project):
    found: dict[str, tuple[tuple[int, ...], str]] = {}
    extra = [File.load(p) for d in project.options.include_dirs for p in sorted(d.glob("*.h"))]
    for file in project.headers + extra:                 # -I wins, because the compiler uses it
        for name, numbers in header_version(file)[2].items():
            if -1 not in numbers:
                found[name] = (numbers, file.path.name)
    for file in project.files:
        for name, i in file.calls(0, len(file.code)):
            if name != "SC_REQUIRE_VERSION":
                continue
            arguments = ["".join(t.text for t in a) for a in file.arguments(i + 1)]
            if len(arguments) != 4 or not all(a.isdigit() for a in arguments[1:]):
                yield file, file.code[i].offset, "needs a name and three numbers"
                continue
            wanted = tuple(int(a) for a in arguments[1:])
            have = found.get(arguments[0])
            if have and have[0] < wanted:
                yield (file, file.code[i].offset, f"{have[1]} is version {'.'.join(map(str, have[0]))}, "
                                                  f"not {'.'.join(arguments[1:])}")


def public_symbols(file: File) -> dict[str, int]:
    """Functions, macros and types that others can use, with their offsets."""
    symbols = {f.name: f.offset for f in file.functions + _declarations(file)}
    symbols.update({m.name: m.offset for m in file.macros if not re.search(r"(_H|_VERSION(_\w+)?)$", m.name)})
    symbols.update({s.name: s.offset for s in file.structs})
    return {n: o for n, o in symbols.items() if not n.startswith("_") and "(" not in n}


@rule("version-bump", 2, "warning", "Names added without a new MINOR version, or removed without a new MAJOR one. "
                                    "(needs --baseline)")
def _version_bump(project: Project):
    old_files = {f.path.name: f for f in project.options.baseline}
    for file in project.headers:
        old = old_files.get(file.path.name)
        if not old:
            continue
        before, now = public_symbols(old), public_symbols(file)
        versions = [next(iter(header_version(f)[2].values()), None) for f in (old, file)]
        if None in versions:
            continue
        was, is_now = versions
        removed, added = sorted(before.keys() - now.keys()), sorted(now.keys() - before.keys())
        if removed and is_now[0] <= was[0]:
            yield (file, 0, f"{_list(removed)} removed since {'.'.join(map(str, was))}: this needs version "
                            f"{was[0] + 1}.0.0", "error")
        elif added and is_now[:2] <= was[:2]:
            yield (file, now[added[0]], f"{_list(added)} added since {'.'.join(map(str, was))}: this needs version "
                                        f"{was[0]}.{was[1] + 1}.0")


def _list(names: list[str]) -> str:
    return ", ".join(names[:5]) + (f" and {len(names) - 5} more" if len(names) > 5 else "") + \
        (" was" if len(names) == 1 else " were")


