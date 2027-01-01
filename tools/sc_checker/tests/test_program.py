"""The command line: files, reports, exit codes, --fix and comments that switch off rules."""
from __future__ import annotations

import json
import shutil
import subprocess

import pytest

import sc_check
from checks import RULES, Rule
from checks.source import File

BAD = "int f(void) {\n    char *p = malloc(4);;\n    return p[0];\n}\n"


@pytest.fixture
def folder(tmp_path, monkeypatch):
    monkeypatch.chdir(tmp_path)
    return tmp_path


def run(capsys, *args) -> tuple[int, str, str]:
    code = sc_check.main([str(a) for a in args])
    out, err = capsys.readouterr()
    return code, out, err


# ---- what is checked ---------------------------------------------------------

def test_folders_files_and_what_is_left_out(folder, capsys):
    for name in ("src/a.c", "src/deep/b.h", "src/c.txt", "build/d.c", "build-x/e.c", ".git/f.c"):
        (folder / name).parent.mkdir(parents=True, exist_ok=True)
        (folder / name).write_text("#pragma once\n")
    assert [p.as_posix() for p in sc_check.find_files([folder.relative_to(folder)])] == ["src/a.c", "src/deep/b.h"]
    assert run(capsys, "src", "src/a.c")[:2] == (0, "2 files: 0 errors, 0 warnings, 0 notes\n")
    assert run(capsys, "build/d.c")[0] == 0                      # a file that is named is always checked


@pytest.mark.parametrize("args, message", [
    (["missing"], "missing does not exist"),
    (["--only", "no-such-rule", "a.c"], "there is no rule no-such-rule"),
    (["--baseline", "no-such-tag", "a.c"], "neither a folder nor a commit"),
    (["empty"], "there are no C files"),
])
def test_wrong_arguments(folder, capsys, args, message):
    (folder / "a.c").write_text("int x;\n")
    (folder / "empty").mkdir()
    code, out, err = run(capsys, *args)
    assert (code, out) == (2, "") and message in err


# ---- exit codes and reports --------------------------------------------------

def test_exit_codes(folder, capsys):
    (folder / "a.c").write_text(BAD)
    (folder / "b.c").write_text("/* TODO: more */\n")
    assert run(capsys, "a.c")[0] == 1
    assert run(capsys, "--fail-on", "error", "a.c")[0] == 0
    assert run(capsys, "b.c")[0] == 0
    assert run(capsys, "--fail-on", "note", "b.c")[0] == 1
    assert run(capsys, "--tier", "1", "--disable", "double-semicolon", "a.c")[0] == 0


def test_a_broken_check_is_reported_and_hides_nothing(folder, capsys, monkeypatch):
    def crash(project):
        raise RuntimeError("oops")
    monkeypatch.setitem(RULES, "todo", Rule("todo", 1, "note", "", crash))
    (folder / "a.c").write_text(BAD)
    code, out, err = run(capsys, "a.c")
    assert code == 2 and "the check todo failed: RuntimeError: oops" in err and "[raw-alloc]" in out


def test_text_report(folder, capsys):
    (folder / "a.c").write_text(BAD)
    out = run(capsys, "a.c")[1]
    assert "a.c:2:25: warning: the second semicolon does nothing [double-semicolon]\n" in out
    assert "\na.c       0         3      0\n" in out
    assert out.endswith("1 files: 0 errors, 3 warnings, 0 notes\n")


def test_json_and_sarif(folder, capsys):
    (folder / "a.c").write_text(BAD)
    report = json.loads(run(capsys, "--format", "json", "a.c")[1])
    assert report["files"] == 1 and report["findings"][0] == {
        "rule": "raw-alloc", "severity": "warning", "file": "a.c", "line": 2, "column": 15,
        "message": "malloc() is not checked by SaferCode: use ALLOC or NEW"}
    code, out, _ = run(capsys, "--format", "sarif", "--output", "r.sarif", "a.c")
    log = json.loads((folder / "r.sarif").read_text())
    assert (code, out, log["version"]) == (1, "", "2.1.0")
    known = {r["id"] for r in log["runs"][0]["tool"]["driver"]["rules"]}
    assert known == set(RULES) and {r["ruleId"] for r in log["runs"][0]["results"]} <= known
    region = log["runs"][0]["results"][0]["locations"][0]["physicalLocation"]["region"]
    assert region == {"startLine": 2, "startColumn": 15}


def test_graph(folder, capsys):
    (folder / "a.c").write_text('#include "b.h"\n#include <stdio.h>\n')
    (folder / "b.h").write_text("#pragma once\n")
    assert run(capsys, "--graph", "g.dot", "a.c", "b.h")[0] == 0
    text = (folder / "g.dot").read_text()
    assert '"a.c" -> "b.h";' in text and "stdio" not in text


def test_list_rules(capsys):
    code, out, _ = run(capsys, "--list-rules")
    assert code == 0 and [line.split()[0] for line in out.splitlines()] == list(RULES)


# ---- comments that switch off rules ------------------------------------------

@pytest.mark.parametrize("line, found", [
    ("char *p = malloc(4);;", {"raw-alloc", "double-semicolon"}),
    ("char *p = malloc(4);; // sc_check: ignore", set()),
    ("char *p = malloc(4);; // sc_check: ignore raw-alloc", {"double-semicolon"}),
    ("char *p = malloc(4);; /* sc_check: ignore raw-alloc, double-semicolon */", set()),
    ("/* sc_check: ignore raw-alloc */\nchar *p = malloc(4);;", {"double-semicolon"}),
    ("char *q; // sc_check: ignore\nchar *p = malloc(4);;", {"raw-alloc", "double-semicolon"}),
])
def test_ignore_comments(folder, capsys, line, found):
    (folder / "a.c").write_text(f"void f(void) {{\n{line}\n}}\n")
    report = json.loads(run(capsys, "--format", "json", "a.c")[1])
    assert {f["rule"] for f in report["findings"]} == found


# ---- --fix -------------------------------------------------------------------

def test_fix_keeps_the_old_file(folder, capsys):
    old = b'int a;;\r\nconst char *s = ";;";;; /* \xc3\xa4;; */\r\nvoid f(void) { for (;;) {} }\r\n'
    (folder / "a.c").write_bytes(old)
    assert run(capsys, "--fix", "a.c")[0] == 0
    assert (folder / "a.c").read_bytes() == \
        b'int a;\r\nconst char *s = ";;"; /* \xc3\xa4;; */\r\nvoid f(void) { for (;;) {} }\r\n'
    assert (folder / "a.c.orig").read_bytes() == old
    (folder / "a.c").write_bytes(old)
    code, _, err = run(capsys, "--fix", "a.c")                   # never replaces an older copy
    assert code == 2 and "already exists" in err and (folder / "a.c").read_bytes() == old


def test_fix_leaves_other_encodings_alone(folder, capsys):
    old = b"int a;; /* \xe4 */\n"
    (folder / "a.c").write_bytes(old)
    code, _, err = run(capsys, "--fix", "a.c")
    assert code == 2 and "not UTF-8" in err and (folder / "a.c").read_bytes() == old
    assert not (folder / "a.c.orig").exists()


# ---- --baseline --------------------------------------------------------------

HEADER = "#pragma once\n/* @sc_version 1.{0}.0 */\n#define A_VERSION_MAJOR 1\n#define A_VERSION_MINOR {0}\n" \
         "#define A_VERSION_PATCH 0\n"


def test_baseline_from_a_folder_and_from_git(folder, capsys):
    (folder / "old").mkdir()
    (folder / "old" / "a.h").write_text(HEADER.format(0) + "int f(void);\n")
    (folder / "new").mkdir()
    (folder / "new" / "a.h").write_text(HEADER.format(0) + "int f(void);\nint g(void);\n")
    assert "g was added since 1.0.0" in run(capsys, "--baseline", "old", "new")[1]
    if not shutil.which("git"):
        pytest.skip("needs git")

    def git(*args):
        subprocess.run(["git", "-c", "user.name=test", "-c", "user.email=test@example.com", *args], check=True,
                       capture_output=True)
    git("init", "-q")
    git("add", "new")
    git("commit", "-q", "-m", "first")
    git("tag", "v1")
    assert run(capsys, "--baseline", "v1", "new")[0] == 0
    (folder / "new" / "a.h").write_text(HEADER.format(1) + "int f(void);\n")
    code, out, _ = run(capsys, "--baseline", "v1", "new")
    assert code == 1 and "g was removed since 1.0.0: this needs version 2.0.0" in out


# ---- reading C ---------------------------------------------------------------

def test_reading_functions_and_variables(tmp_path):
    file = File(tmp_path / "a.c", r'''
extern "C" {
static inline int first(const char *name, int (*call)(void), int list[4]) { return 0; }
}
struct s { int x; };
int table[] = { 1, 2 };
TEST(second) { if (1) { } }
#ifdef A
int third(void) { if (a) {
#else
int third(void) { if (b) {
#endif
    unsigned long n = 1, *p = &n; item_t *q; char text[10]; n = 2; a * b; return first("}", 0, 0);
} }
int fourth(void) { return '"'; }
''')
    assert [f.name for f in file.functions][:2] == ["first", "TEST(second)"] and file.functions[-1].name == "fourth"
    assert [(p.name, p.type) for p in file.functions[0].params][:1] == [("name", "const char *")]
    body = File(tmp_path / "b.c", "void f(void) { unsigned long n = g(1, 2), *p = &n; item_t *q; char text[10]; "
                                  "n = 2; for (int i = 0; i < 2; i++) h(i); return; }").functions[0]
    assert [(v.name, v.type) for v in body.file.variables(body)] == [
        ("n", "unsigned long"), ("p", "unsigned long *"), ("q", "item_t *"), ("text", "char"), ("i", "int")]


def test_reading_structs(tmp_path):
    file = File(tmp_path / "a.h", "typedef struct { int a, *b; int bits : 3; void (*call)(int x); int c[2]; } t;\n"
                                  "struct tag { union { int u; } in; t other; };\nstruct later;\n")
    assert [(s.name, s.members) for s in file.structs] == [("t", ["a", "b", "call", "c"]), ("struct tag", ["in", "other"])]


@pytest.mark.parametrize("text", ["", "{", "}", ")", '"', "'", "/*", "#", "#define", "#include", "int f(", "int f() {",
                                  "struct", "typedef struct {", "a[", "#if\n#else\n#else\n#endif\n#endif", "\\", "x =",
                                  "void f(void) { fopen", "void f(void) { f = fopen(", "void f(void) { p = NEW(x)",
                                  "SC_REQUIRE_VERSION(", "void f(void) { sc_reftracker_add(&t, ); }", "void f(int i) { int a[", "\x00\x01", "for (;;", "if"])
def test_incomplete_files_are_no_problem(tmp_path, text):
    for name in ("a.c", "a.h"):
        (tmp_path / name).write_text(text)
        assert sc_check.main([str(tmp_path / name)]) in (0, 1)
