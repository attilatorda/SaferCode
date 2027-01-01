# sc_checker

Finds mistakes in C code that uses SaferCode. It needs Python 3.9 or newer, and nothing
else.

```sh
python tools/sc_checker/sc_check.py src include
python tools/sc_checker/sc_check.py --list-rules
```

How to use it, and what the rules mean:
[Checking your code](../../docs/wiki/Checker.md).

## How it is built

- `sc_check.py` is the program: arguments, files, reports, `--fix`.
- `checks/source.py` reads C: tokens, functions, variables, structs.
- `checks/tier1.py` has the rules that need tokens and preprocessor lines,
  `tier2.py` the ones that look at functions, and `tier3.py` the ones that need the
  whole project.

## Adding a rule

Write a function with `@rule(name, tier, severity, summary)` that yields
`(file, offset, message)`. Then add samples to `tests/test_rules.py`: at least one that
it finds, and one that it has to leave alone. A rule without both fails the tests.

```sh
python -m pip install pytest
python -m pytest tools/sc_checker/tests
```
