# sc_checker

A static checker for code that uses SaferCode. **The checks themselves do not exist
yet**; they are planned for version 2.0. Running it says so and ends with exit
code 2.

```bash
python sc_check.py [directory]
```

- `sc_check.py` runs all checks and prints a report. Exit code 0 means no errors, 1
  means errors, 2 means nothing was checked.
- `check_tier1_regex.py`, `check_tier2_ast.py` and `check_tier3_callgraph.py` will
  hold the checks.
- `tests/` has the tests: `python -m pytest tests`, started in this folder.
