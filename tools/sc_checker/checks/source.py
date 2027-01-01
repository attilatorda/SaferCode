"""Reads C files: tokens, preprocessor lines, functions, variables and structs.

This is no compiler. It does not expand macros or know types, but it never mistakes
text in a string or a comment for code, and it copes with #if in the middle of a
function. That is enough for the checks, and it needs nothing but Python.
"""
from __future__ import annotations

import bisect
import re
from dataclasses import dataclass, field
from functools import cached_property
from pathlib import Path

KEYWORDS = frozenset(
    "auto break case char const continue default do double else enum extern float for goto if inline int long "
    "register restrict return short signed sizeof static struct switch typedef union unsigned void volatile while "
    "_Alignas _Alignof _Atomic _Bool _Generic _Noreturn _Static_assert _Thread_local defined __attribute__ "
    "__declspec __extension__ __asm__ asm".split())
TYPE_WORDS = frozenset(
    "char const double enum float int long register short signed static struct union unsigned void volatile _Bool "
    "_Atomic".split())

_TOKEN = re.compile(r"""
    (?P<comment>//(?:\\\r?\n|[^\n])*|/\*.*?(?:\*/|\Z))
  | (?P<str>(?:u8|[uUL])?"(?:\\.|[^"\\\n])*"?)
  | (?P<char>[uUL]?'(?:\\.|[^'\\\n])*'?)
  | (?P<id>[A-Za-z_$][A-Za-z0-9_$]*)
  | (?P<num>\.?[0-9](?:[eEpP][+-]|[A-Za-z0-9_.'])*)
  | (?P<newline>\n)
  | (?P<space>(?:[ \t\r\f\v]|\\\r?\n)+)
  | (?P<punct>\.\.\.|->|\+\+|--|<<=|>>=|<<|>>|<=|>=|==|!=|&&|\|\||\#\#|[-+*/%&|^]=|.)
""", re.X | re.S)


@dataclass(frozen=True)
class Token:
    kind: str          # comment str char id num punct directive end
    text: str
    offset: int


@dataclass
class Directive:
    name: str          # include, define, ifndef, ...
    tokens: list[Token]
    offset: int

    @property
    def text(self) -> str:
        return " ".join(t.text for t in self.tokens)


@dataclass
class Macro:
    name: str
    params: list[str] | None
    body: list[Token]
    offset: int


@dataclass
class Variable:
    name: str
    type: str                     # "const char * *"
    array: list[Token] | None     # the size of an array
    index: int                    # of its name in File.code


@dataclass
class Function:
    name: str
    static: bool
    params: list[Variable]
    start: int                    # of the body in File.code: the index of {
    end: int                      # and of }
    offset: int
    returns: str = ""
    file: "File" = None           # type: ignore[assignment]

    @property
    def body(self) -> list[Token]:
        return self.file.code[self.start + 1:self.end]


@dataclass
class Struct:
    name: str
    offset: int
    members: list[str] = field(default_factory=list)
    open_array: str | None = None       # the member whose array has no size


class File:
    def __init__(self, path: Path, text: str):
        self.path = path
        self.text = text
        self.is_header = path.suffix in (".h", ".hpp", ".inc")
        self.code: list[Token] = []            # with directives, without comments
        self.comments: list[Token] = []
        self.directives: list[Directive] = []
        self._read()

    @classmethod
    def load(cls, path: Path) -> "File":
        return cls(path, path.read_bytes().decode("utf-8", "replace"))

    # ---- positions ----
    @cached_property
    def _line_starts(self) -> list[int]:
        return [0] + [m.end() for m in re.finditer("\n", self.text)]

    def position(self, offset: int) -> tuple[int, int]:
        """Line and column, both counted from 1."""
        line = bisect.bisect_right(self._line_starts, offset)
        return line, offset - self._line_starts[line - 1] + 1

    def line(self, offset: int) -> int:
        return self.position(offset)[0]

    # ---- tokens ----
    def _read(self) -> None:
        line_is_empty, directive = True, None
        for m in _TOKEN.finditer(self.text):
            kind, token = m.lastgroup, Token(m.lastgroup or "punct", m.group(), m.start())
            if kind == "space":
                continue
            if kind == "newline":
                line_is_empty, directive = True, None
            elif kind == "comment":
                self.comments.append(token)
            elif directive is not None:
                if directive.name:
                    directive.tokens.append(token)
                else:
                    directive.name = token.text
            elif line_is_empty and token.text == "#":
                directive = Directive("", [], token.offset)
                self.directives.append(directive)
                self.code.append(Token("directive", str(len(self.directives) - 1), token.offset))
                line_is_empty = False
            else:
                line_is_empty = False
                self.code.append(token)
        # So that rules can look at the next tokens without asking whether there are any.
        self.code += [Token("end", "", len(self.text))] * 10

    # ---- the preprocessor ----
    @cached_property
    def includes(self) -> list[tuple[str, int]]:
        found = []
        for d in self.directives:
            if d.name == "include" and d.tokens:
                first = d.tokens[0].text
                name = first.strip('"') if first.startswith('"') else "".join(t.text for t in d.tokens).strip("<>")
                found.append((name, d.offset))
        return found

    @cached_property
    def macros(self) -> list[Macro]:
        found = []
        for d in self.directives:
            if d.name != "define" or not d.tokens:
                continue
            name, rest, params = d.tokens[0], d.tokens[1:], None
            if rest and rest[0].text == "(" and rest[0].offset == name.offset + len(name.text):
                close = next((i for i, t in enumerate(rest) if t.text == ")"), len(rest) - 1)
                params = [t.text for t in rest[1:close] if t.text != ","]
                rest = rest[close + 1:]
            found.append(Macro(name.text, params, rest, d.offset))
        return found

    # ---- brackets ----
    @cached_property
    def partner(self) -> dict[int, int]:
        """The index of the other bracket, for every bracket in code. After #else,
        counting starts again where the #if was."""
        pairs: dict[int, int] = {}
        stack: list[int] = []
        saved: list[list[int]] = []
        for i, t in enumerate(self.code):
            if t.kind == "directive":
                name = self.directives[int(t.text)].name
                if name in ("if", "ifdef", "ifndef"):
                    saved.append(list(stack))
                elif name in ("else", "elif") and saved:
                    stack = list(saved[-1])
                elif name == "endif" and saved:
                    saved.pop()
            elif t.kind == "punct" and t.text in "([{":
                stack.append(i)
            elif t.kind == "punct" and t.text in ")]}" and stack:
                start = stack.pop()
                pairs.setdefault(start, i)
                pairs[i] = start
        return pairs

    def arguments(self, open_paren: int) -> list[list[Token]]:
        """The arguments of a call, split at its commas."""
        end = self.partner.get(open_paren, open_paren)
        parts: list[list[Token]] = [[]]
        i = open_paren + 1
        while i < end:
            t = self.code[i]
            if t.text == ",":
                parts.append([])
            elif t.text in ("(", "[", "{") and t.kind == "punct" and i in self.partner:
                parts[-1] += self.code[i:self.partner[i] + 1]
                i = self.partner[i]
            elif t.kind != "directive":
                parts[-1].append(t)
            i += 1
        return [] if parts == [[]] else parts

    # ---- functions ----
    @cached_property
    def functions(self) -> list[Function]:
        found, i, begin, code = [], 0, 0, self.code
        while i < len(code):
            t = code[i]
            if t.kind == "directive" or t.text == ";":
                begin = i + 1
            elif t.text in ("(", "[") and t.kind == "punct":
                i = self.partner.get(i, i)
            elif t.text == "{" and t.kind == "punct":
                if i >= 2 and code[i - 1].kind == "str" and code[i - 2].text == "extern":
                    begin = i + 1                       # extern "C" {
                else:
                    function = self._function_at(begin, i)
                    if function:
                        found.append(function)
                    i = self.partner.get(i, i)
                    if function:
                        begin = i + 1
            elif t.text == "}":
                begin = i + 1
            i += 1
        return found

    def _function_at(self, begin: int, brace: int) -> Function | None:
        code, close = self.code, brace - 1
        if close < begin + 2 or code[close].text != ")" or close not in self.partner:
            return None
        paren = self.partner[close]
        name = code[paren - 1]
        if paren - 1 < begin or name.kind != "id" or name.text in KEYWORDS:
            return None
        before = [t.text for t in code[begin:paren - 1]]
        if "=" in before:
            return None
        text = name.text
        if not before:                                  # TEST(something) { ... }
            text += "(" + " ".join(t.text for t in code[paren + 1:close]) + ")"
        params = [] if not before else [
            v for v in (self._variable(part, paren) for part in self.arguments(paren)) if v]
        return Function(text, "static" in before, params, brace, self.partner.get(brace, len(code) - 1),
                        name.offset, " ".join(before), self)

    @staticmethod
    def _variable(part: list[Token], index: int) -> Variable | None:
        array = None
        for i, t in enumerate(part):
            if t.text == "[":
                array = part[i + 1:-1] if part[-1].text == "]" else []
                part = part[:i]
                break
        names = [i for i, t in enumerate(part) if t.kind == "id" and t.text not in KEYWORDS]
        if not part or not names or len(part) < 2:
            return None
        at = names[-1]
        return Variable(part[at].text, " ".join(t.text for t in part[:at]), array, index)

    def variables(self, function: Function) -> list[Variable]:
        """The local variables of a function, without its parameters."""
        code, found, i = self.code, [], function.start + 1
        while i < function.end:
            before = code[i - 1]
            starts = before.kind == "directive" or before.text in (";", "{", "}", ")") or (
                before.text == "(" and code[i - 2].text == "for")
            if starts and code[i].kind == "id" and (code[i].text not in KEYWORDS or code[i].text in TYPE_WORDS):
                i = max(i, self._declaration(i, function.end, found))
            i += 1
        return found

    def _declaration(self, i: int, end: int, found: list[Variable]) -> int:
        code, words = self.code, []
        while i < end and (code[i].kind == "id" or code[i].text == "*"):
            words.append(i)
            i += 1
        # type name; type *name = ...; but not: name = ...; or name(...)
        if len(words) < 2 or code[words[-1]].kind != "id" or code[i].text not in ("=", ";", ",", "["):
            return words[0]
        names = [w for w in words if code[w].kind == "id" and code[w].text not in TYPE_WORDS]
        if not names or names[-1] != words[-1]:
            return words[0]
        if len(names) == 1 and not any(code[w].text in TYPE_WORDS for w in words):
            return words[0]
        base = " ".join(code[w].text for w in words[:-1])
        base_type = base.split(" *")[0]
        name = words[-1]
        while True:
            array = None
            if code[i].text == "[":
                array = code[i + 1:self.partner.get(i, i + 1)]
                i = self.partner.get(i, i) + 1
            found.append(Variable(code[name].text, base, array, name))
            while i < end and code[i].text not in (",", ";"):            # the value
                i = self.partner.get(i, i) + 1 if code[i].text in ("(", "[", "{") else i + 1
            if i >= end or code[i].text == ";":
                return i - 1
            i += 1
            stars = 0
            while code[i].text == "*":
                stars, i = stars + 1, i + 1
            if code[i].kind != "id":
                return i
            name, base = i, base_type + " *" * stars
            i += 1

    # ---- calls ----
    def calls(self, start: int, end: int) -> list[tuple[str, int]]:
        """(name, index of the name) for everything that looks like name(...)."""
        return [(t.text, i) for i, t in enumerate(self.code[start:end], start)
                if t.kind == "id" and t.text not in KEYWORDS and i + 1 < len(self.code)
                and self.code[i + 1].text == "(" and self.code[i - 1].text not in ("->", ".")]

    # ---- structs ----
    @cached_property
    def structs(self) -> list[Struct]:
        """Named structs and unions that are complete, with the names of their members."""
        found, code = [], self.code
        for i, t in enumerate(code):
            if t.text not in ("struct", "union") or t.kind != "id" or i + 2 >= len(code):
                continue
            tag, brace = None, i + 1
            if code[brace].kind == "id":
                tag, brace = code[brace].text, brace + 1
            if code[brace].text != "{" or brace not in self.partner or self._depth(i) > 0:
                continue
            end = self.partner[brace]
            after = code[end + 1] if end + 1 < len(code) else t
            if code[i - 1].text == "typedef" and after.kind == "id" and code[end + 2].text == ";":
                name = after.text
            elif tag:
                name = f"{t.text} {tag}"
            else:
                continue
            found.append(Struct(name, t.offset, *self._members(brace, end)))
        return found

    def _depth(self, index: int) -> int:
        return self._depths[index]

    @cached_property
    def _depths(self) -> list[int]:
        depths, closes = [], []
        for i, t in enumerate(self.code):
            while closes and i > closes[-1]:
                closes.pop()
            depths.append(len(closes))
            if t.text == "{" and i in self.partner and self.code[i - 1].kind != "str":
                closes.append(self.partner[i])
        return depths

    def _members(self, brace: int, end: int) -> tuple[list[str], str | None]:
        """Members whose address can be taken: no bit-fields."""
        names, i, last, bits, pointer, open_array = [], brace + 1, None, False, None, None
        while i < end:
            t = self.code[i]
            if t.text in (",", ";"):
                name = pointer or last
                if name and not bits:
                    names.append(name)
                last, bits, pointer = None, False, None
            elif t.text == ":":
                bits = True
            elif t.text == "(" and self.code[i + 1].text == "*" and i in self.partner:       # (*name)(...)
                inner = [x.text for x in self.code[i:self.partner[i]] if x.kind == "id"]
                pointer = pointer or (inner[0] if inner else None)
                i = self.partner[i]
            elif t.text in ("(", "[", "{") and i in self.partner:
                if t.text == "[" and self.partner[i] == i + 1:
                    open_array = last
                i = self.partner[i]
            elif t.kind == "id" and t.text not in KEYWORDS:
                last = t.text
            i += 1
        return names, open_array

    # ---- what the user does not want to hear about ----
    @cached_property
    def ignored(self) -> dict[int, set[str]]:
        """Line -> rules, from comments such as  // sc_check: ignore raw-alloc"""
        lines: dict[int, set[str]] = {}
        for c in self.comments:
            m = re.search(r"sc_check:\s*ignore\b([\w\s,-]*)", c.text)
            if not m:
                continue
            rules = set(re.findall(r"[a-z][\w-]+", m[1])) or {"*"}
            first, last = self.line(c.offset), self.line(c.offset + len(c.text) - 1)
            alone = not self.text[self._line_starts[first - 1]:c.offset].strip()
            for n in range(first, last + 1 + alone):          # a comment of its own means the next line
                lines.setdefault(n, set()).update(rules)
        return lines
