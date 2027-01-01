"""Tests for sc_check orchestrator and per-check modules."""

from pathlib import Path

import check_tier1_regex
import check_tier2_ast
import check_tier3_callgraph
import sc_check


def test_individual_checks_return_list(tmp_path: Path):
    assert isinstance(check_tier1_regex.run(tmp_path), list)
    assert isinstance(check_tier2_ast.run(tmp_path), list)
    assert isinstance(check_tier3_callgraph.run(tmp_path), list)


def test_missing_checks_are_not_reported_as_passed(tmp_path: Path, capsys):
    statuses, findings = sc_check.run_all_checks(tmp_path)
    assert len(statuses) == 3
    assert not any(s["passed"] for s in statuses)
    assert findings == []
    assert sc_check.main([str(tmp_path)]) == 2
    assert "[PASS]" not in capsys.readouterr().out


def _with_check(monkeypatch, fn):
    monkeypatch.setattr(sc_check, "CHECKS", [sc_check.CheckEntry("sample", fn)])


def test_main_returns_error_for_missing_directory(tmp_path: Path):
    missing = tmp_path / "does_not_exist"
    rc = sc_check.main([str(missing)])
    assert rc == 1


def test_exit_code_follows_the_findings(tmp_path: Path, monkeypatch):
    _with_check(monkeypatch, lambda target: [])
    assert sc_check.main([str(tmp_path)]) == 0
    _with_check(monkeypatch, lambda target: [{"severity": "warning"}])
    assert sc_check.main([str(tmp_path)]) == 0
    _with_check(monkeypatch, lambda target: [{"severity": "error"}])
    assert sc_check.main([str(tmp_path)]) == 1


def test_a_crashing_check_is_a_failure(tmp_path: Path, monkeypatch):
    def crash(target):
        raise RuntimeError("broken")
    _with_check(monkeypatch, crash)
    assert sc_check.main([str(tmp_path)]) == 1
