"""Every rule has to find its bad samples and to leave the good ones alone."""
from __future__ import annotations

import shutil
from pathlib import Path

import pytest

from checks import RULES, Options, Project
from checks.source import File

GUARD = "#ifndef A_H\n#define A_H\n{}\n#endif\n"
VERSIONS = "/* @sc_version {0}.{1}.{2} */\n#define SC_A_VERSION_MAJOR {0}\n#define SC_A_VERSION_MINOR {1}\n" \
           "#define SC_A_VERSION_PATCH {2}\n"


def function(body: str, parameters: str = "void") -> dict[str, str]:
    return {"a.c": f"int f({parameters}) {{\n{body}\n}}\n"}


# rule: [(files, part of the message, or None for a good sample)]
SAMPLES = {
    "double-semicolon": [
        (function("int a = 1;;\nreturn a;"), "second semicolon"),
        (function("g();\n;"), "second semicolon"),
        (function("for (;;) { if (g()) break; }"), None),
        (function("for (int i = 0;; i++) g(i);"), None),
        (function('puts(";;"); /* ;; */'), None),
    ],
    "todo": [
        ({"a.c": "/* TODO: free this */\n"}, "TODO: free this"),
        ({"a.c": "// FIXME(ann) too slow\n"}, "FIXME: too slow"),
        ({"a.c": 'const char *s = "TODO"; /* todos are fine, TODOS too */\n'}, None),
    ],
    "header-guard": [
        ({"a.h": "int f(void);\n"}, "no include guard"),
        ({"a.h": "#ifndef A_H\n#define B_H\nint f(void);\n#endif\n"}, "tests A_H, but B_H is defined"),
        ({"a.h": "#ifndef A_H\nint f(void);\n#endif\n"}, "never defined"),
        ({"a.h": GUARD.format("int f(void);")}, None),
        ({"a.h": "#if !defined(A_H)\n#define A_H\n#endif\n"}, None),
        ({"a.h": "#pragma once\nint f(void);\n"}, None),
        ({"a.c": "int f(void);\n"}, None),
    ],
    "log-not-closed": [
        (function('sc_log_init(SC_LOG_FILE, SC_LOG_INFO, "a.log"); return 0;'), "never calls sc_log_close"),
        (function('sc_log_init(SC_LOG_FILE, SC_LOG_INFO, "a.log"); sc_log_close(); return 0;'), None),
    ],
    "macro-depth": [
        ({"a.c": "#define A 1\n#define B A\n#define C B\n#define D C\nint x = D;\n"}, "D expands through 4 levels"),
        ({"a.c": "#define A 1\n#define B A\n#define C B\nint x = C;\n"}, None),
        ({"a.c": "#define A B\n#define B A\nint x;\n"}, None),
    ],
    "unused-define": [
        ({"a.c": "#define OLD 1\nint x;\n"}, "nothing uses the macro OLD"),
        ({"a.h": "#define _HELPER 1\nint x;\n"}, "nothing uses the macro _HELPER"),
        ({"a.c": "#define SIZE 1\nint x[SIZE];\n"}, None),
        ({"a.c": "#define INNER 1\n#define OUTER INNER\nint x = OUTER;\n"}, None),
        ({"a.h": "#define PUBLIC 1\n"}, None),
        ({"a.c": "#define OPTION 1\n#include <library.h>\n"}, None),
        ({"a.c": '#define OPTION 1\n#include "b.h"\n', "b.h": "#ifdef OPTION\nint x;\n#endif\n"}, None),
        ({"a.c": "#define _POSIX_C_SOURCE 200809L\nint x;\n"}, None),
    ],
    "version-tag": [
        ({"include/sc_a.h": VERSIONS.format(1, 2, 0).replace("@sc_version", "")}, "no @sc_version"),
        ({"include/sc_a.h": "/* @sc_version 1.2.0 */\n"}, "no SC_A_VERSION_MAJOR"),
        ({"include/sc_a.h": VERSIONS.format(1, 2, 0).replace("1.2.0", "soon")}, '"soon" is not a version'),
        ({"include/sc_a.h": VERSIONS.format(1, 2, 0)}, None),
        ({"src/sc_a.h": "int x;\n"}, None),
    ],
    "version-mismatch": [
        ({"a.h": VERSIONS.format(1, 2, 0).replace("1.2.0", "1.3.0")}, "@sc_version is 1.3.0, but the SC_A_VERSION"),
        ({"a.h": "/* @sc_version 1.0.0 */\n#define SC_A_VERSION_MAJOR 1\n"}, "not all defined"),
        ({"a.h": VERSIONS.format(1, 2, 0) + "#define SC_A_VERSION SC_MAKE_VERSION(1, 1, 0)\n"}, "does not agree"),
        ({"a.h": VERSIONS.format(1, 2, 0) + "#define SC_A_VERSION SC_MAKE_VERSION(1, 2, 0)\n"}, None),
        ({"a.h": "#define XXH_VERSION_MAJOR 0\n"}, None),
    ],
    "raw-alloc": [
        (function("char *p = malloc(4);"), "use ALLOC or NEW"),
        (function("free(p);"), "use FREE"),
        (function("char *p = ALLOC(4);\nFREE(p);"), None),
        (function("pool->free(p); allocator.malloc(4);"), None),
    ],
    "raw-fopen": [
        (function('FILE *f = fopen("a", "r");\nif (!f) return -1;\nif (fgetc(f) == 1) return -1;\n'
                  'fclose(f);\nreturn 0;').copy(), None),
        (function('FILE *f = fopen("a", "r");\nint n;\nif (!f) return -1;\nn = fgetc(f);\nif (n == 1) return -1;\n'
                  "fclose(f);\nreturn 0;"), "f: the return in line 6 leaves it open"),
        (function('FILE *f = fopen("a", "r");\nif (f) fputs("x", f);'), "nothing closes it"),
        (function('FILE *f = fopen("a", "r");\nif (f == NULL) { puts("no"); return -1; }\nfclose(f);\nreturn 0;'), None),
        (function('AUTO_FILE FILE *f = fopen("a", "r");\nif (g()) return -1;\nreturn 0;'), None),
        (function('FILE *f = fopen("a", "r");\nreturn f;'), None),
        (function('FILE *f = fopen("a", "r");\nself->file = f;'), None),
        (function('FILE *f = fopen("a", "r");\nread_all(f);'), None),
    ],
    "unchecked-alloc": [
        (function("item *p = NEW(item);\np->x = 1;"), "p can be NULL: nothing tests the result of NEW in line 2"),
        (function("char *p = ALLOC(4);\nmemcpy(p, q, 4);"), "p can be NULL"),
        (function("s->name = ALLOC(4);\ns->name[0] = 0;"), "s->name can be NULL"),
        (function("list[i] = NEW(item);\nlist[i]->x = 1;"), "list[i] can be NULL"),
        (function("char *p = (char*)malloc(4);\n*p = 0;"), "p can be NULL"),
        (function("NEW(item)->x = 1;"), "used without a test"),
        (function("item *p = NEW(item);\nif (!p) return -1;\np->x = 1;"), None),
        (function("item *p = NEW(item);\nif (p != NULL && p->x) return 1;"), None),
        (function("item *p = NEW(item);\nASSERT(p);\np->x = 1;"), None),
        (function("item *p;\nif ((p = NEW(item)) == NULL) return -1;\np->x = 1;"), None),
        (function("must((p = NEW(item)) != NULL);\np->x = 1;"), None),
        (function("item *p = NEW(item);\nreturn p;"), None),
        (function("item *p = NEW(item);\np = other();\np->x = 1;"), None),
        (function("*at = NEW(item);\nif (*at) (*at)->x = 1;"), None),
        (function("*at = NEW(item);\n(*at)->x = 1;"), "*at can be NULL"),
        (function("int n = a * b;\nchar *b = ALLOC(4);\nn = a * b;"), None),
    ],
    "reftracker-balance": [
        (function("item *p = q;\nsc_reftracker_add(&t, (void**)&p);\nreturn 0;"), "p ends with this function, but t"),
        (function("item *p = q;\nsc_reftracker_add(&t, (void**)&p);\nsc_reftracker_remove(&t, (void**)&p);"), None),
        (function("item *p = q;\nsc_reftracker_t t;\nsc_reftracker_add(&t, (void**)&p);\nsc_reftracker_free(&t);"), None),
        (function("sc_reftracker_add(&t, (void**)&self->target);"), None),
        (function("static item *p;\nsc_reftracker_add(&t, (void**)&p);"), None),
    ],
    "function-length": [
        (function("g();\n" * 100), "f has 103 lines"),
        (function("g();\n" * 97), None),
    ],
    "string-signature": [
        ({"a.h": "int a(const char *s);\nint b(const char *s);\nint c(const SC_String *s);\n"}, "c takes SC_String*"),
        ({"a.h": "int a(const char *s);\nint b(char *out, size_t size);\n"}, None),
        ({"a.h": "int a(const SC_String *s);\nint b(SC_String *s, int n);\n"}, None),
    ],
    "mixed-units": [
        ({"a.c": "SC_UNIT_DEFINE(meters, double);\nSC_UNIT_DEFINE(seconds, double);\n"
                 "double f(meters a, seconds b) { return a.value + b.value; }\n"}, "a is in meters, but b is in seconds"),
        ({"a.c": "SC_UNIT_DEFINE(meters, double);\nSC_UNIT_DEFINE(seconds, double);\n"
                 "double f(meters a, seconds b) { meters c = a; return a.value / b.value + c.value - a.value; }\n"}, None),
    ],
    "unchecked-index": [
        (function("int a[4];\na[4] = 1;"), "a[4] is outside: the array has 4 elements"),
        ({"a.c": "#define SIZE 8\nvoid f(void) { int a[SIZE]; a[0x8] = 1; }\n"}, "the array has 8 elements"),
        (function("int a[4];\nreturn a[i];", "int i"), "nothing checks the parameter i"),
        (function("int a[4];\nreturn a[3];"), None),
        (function("int a[4];\nint *end = &a[4];"), None),
        (function("int a[4];\nif (i < 0 || i >= 4) return 0;\nreturn a[i];", "int i"), None),
        (function("int a[4];\nfor (int i = 0; i < 4; i++) a[i] = i;"), None),
        (function("int a[4];\nreturn GETS(a, i);", "int i"), None),
    ],
    "version-requirement": [
        ({"a.h": VERSIONS.format(1, 2, 0), "a.c": "SC_REQUIRE_VERSION(SC_A, 1, 3, 0);\n"}, "a.h is version 1.2.0, not 1.3.0"),
        ({"a.c": "SC_REQUIRE_VERSION(SC_A, 1, x, 0);\n"}, "needs a name and three numbers"),
        ({"a.h": VERSIONS.format(1, 10, 0), "a.c": "SC_REQUIRE_VERSION(SC_A, 1, 9, 5);\n"}, None),
        ({"a.c": "SC_REQUIRE_VERSION(SC_UNKNOWN, 1, 9, 5);\n"}, None),
    ],
    "recursion": [
        ({"a.c": "int f(int n) { return n ? f(n - 1) : 0; }\n"}, "f calls itself"),
        ({"a.c": "int b(void);\nint a(void) { return b(); }\n", "b.c": "int a(void);\nint b(void) { return a(); }\n"},
         "recursion: a -> b -> a"),
        ({"a.c": "int a(void) { return b(); }\nint b(void) { return 0; }\nint c(void) { return a() + b(); }\n"}, None),
        ({"a.c": "static int g(void) { return 0; }\nint a(void) { return g(); }\n",
          "b.c": "static int g(void) { return a(); }\n"}, None),
        ({"a.c": "int f(int (*f)(void)) { return f(); }\n"}, None),
    ],
    "include-cycle": [
        ({"a.h": '#include "b.h"\nint a(b_t *b);\n', "b.h": '#include "a.h"\ntypedef struct { int x; } b_t;\n'},
         "a.h -> b.h -> a.h. Break the circle here: b.h uses nothing from a.h"),
        ({"a.h": '#include "b.h"\n', "b.h": '#include "c.h"\n', "c.h": "int x;\n"}, None),
    ],
}

NEW_NAME = "int f(void);\nint g(void);\n"
STRUCT = "typedef struct {{ {} }} point;\n"
# The same for rules that compare with an older version: (old header, new header, message)
CHANGES = {
    "version-bump": [
        (VERSIONS.format(1, 2, 0) + "int f(void);\n", VERSIONS.format(1, 2, 1) + NEW_NAME, "g was added since 1.2.0: "
                                                                                          "this needs version 1.3.0"),
        (VERSIONS.format(1, 2, 0) + NEW_NAME, VERSIONS.format(1, 3, 0) + "int f(void);\n", "needs version 2.0.0"),
        (VERSIONS.format(1, 2, 0) + "int f(void);\n", VERSIONS.format(1, 3, 0) + NEW_NAME, None),
        (VERSIONS.format(1, 2, 0) + NEW_NAME, VERSIONS.format(2, 0, 0) + "int f(void);\n", None),
        (VERSIONS.format(1, 2, 0) + NEW_NAME, VERSIONS.format(1, 2, 1) + NEW_NAME + "int _private(void);\n", None),
    ],
    "abi-break": [
        (STRUCT.format("int x, y;"), STRUCT.format("int x, z, y;"), "point: size 8 -> 12; y moved from 4 to 8"),
        (STRUCT.format("int x, y;"), STRUCT.format("int x; float w;"), "y is gone"),
        (STRUCT.format("int x; char y;"), STRUCT.format("int x; short y;"), "y has 2 bytes, not 1"),
        (STRUCT.format("int x;\n#ifdef NO\nint other;\n#endif\nint y;"), STRUCT.format("int x, y;"), None),
        (STRUCT.format("int n; char text[];"), STRUCT.format("int n; char text[];"), None),
        (STRUCT.format("int n; char text[];"), STRUCT.format("long long n; char text[];"), "text moved from 4 to 8"),
        (STRUCT.format("int x; void (*call)(int); int n[3];"), STRUCT.format("int x; void (*call)(long); int n[3];"), None),
        (VERSIONS.format(1, 0, 0) + STRUCT.format("int x;"), VERSIONS.format(2, 0, 0) + STRUCT.format("long long x;"), None),
    ],
}


def project(folder: Path, files: dict[str, str], **options) -> Project:
    loaded = []
    for name, text in files.items():
        path = folder / name
        path.parent.mkdir(parents=True, exist_ok=True)
        path.write_text(text, encoding="utf-8")
        loaded.append(File.load(path))
    return Project(loaded, Options(**options))


def verify(rule: str, p: Project, message: str | None):
    messages = [f.message for f in RULES[rule].findings(p)]
    if message is None:
        assert messages == []
    else:
        assert len(messages) == 1 and message in messages[0], messages


def test_every_rule_has_bad_and_good_samples():
    for name in RULES:
        samples = [s[-1] for s in {**SAMPLES, **CHANGES}[name]]
        assert None in samples and any(samples), name


@pytest.mark.parametrize("rule, files, message", [(r, *s) for r, samples in SAMPLES.items() for s in samples])
def test_rule(tmp_path, rule, files, message):
    verify(rule, project(tmp_path, files), message)


@pytest.mark.parametrize("rule, old, new, message", [(r, *s) for r, samples in CHANGES.items() for s in samples])
def test_change(tmp_path, rule, old, new, message):
    compiler = next((c for c in ("gcc", "clang", "cc") if shutil.which(c)), None)
    if rule == "abi-break" and not compiler:
        pytest.skip("needs a C compiler")
    before = project(tmp_path / "old", {"a.h": old}).files
    verify(rule, project(tmp_path / "new", {"a.h": new}, baseline=before, compiler=compiler), message)


@pytest.mark.parametrize("count, message", [("2", "point: size 8 -> 12"), ("3", None)])
def test_abi_break_with_headers_in_two_folders(tmp_path, count, message):
    """Each version includes its own base.h, from a folder that no -I names."""
    compiler = next((c for c in ("gcc", "clang", "cc") if shutil.which(c)), None)
    if not compiler:
        pytest.skip("needs a C compiler")
    files = {"more/a.h": '#include "base.h"\n' + STRUCT.format("int n[COUNT];")}
    before = project(tmp_path / "old", {**files, "base/base.h": f"#define COUNT {count}\n"}).files
    after = project(tmp_path / "new", {**files, "base/base.h": "#define COUNT 3\n"}, baseline=before,
                    compiler=compiler)
    verify("abi-break", after, message)
