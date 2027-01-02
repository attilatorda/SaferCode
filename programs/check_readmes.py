#!/usr/bin/env python3
"""Run the commands in the README files and compare what they print.

    python programs/check_readmes.py build/programs [--update]

A block that starts with ```console (or more backticks, if the output contains three of them)
has commands and their output:

    $ words sample/alice.txt 2
    119 words, 81 different ones
         7  the
         5  her

Each README has its own copy of its folder, so the commands can create files there. They run
one after the other. `cat FILE` works, too. Messages that go to the standard error output are
compared only if there is nothing else. --update writes the real output into the files.
"""
import argparse
import pathlib
import re
import shlex
import shutil
import subprocess
import sys
import tempfile

HERE = pathlib.Path(__file__).resolve().parent
BLOCK = re.compile(r"^(?P<fence>`{3,})console\n(?P<body>.*?)^(?P=fence)$", re.S | re.M)


def run(command, programs, folder):
    name, *args = shlex.split(command)
    if name == "cat":
        return "".join((folder / a).read_text(encoding="utf-8") for a in args)
    path = shutil.which(name, path=str(programs))
    if not path:
        return f"there is no program {name} in {programs}\n"
    done = subprocess.run([path, *args], cwd=folder, capture_output=True, timeout=60)
    return (done.stdout or done.stderr).decode("utf-8").replace("\r\n", "\n")


def real_block(block, programs, folder):
    commands = [line for line in block.splitlines() if line.startswith("$ ")]
    parts = []
    for command in commands:
        out = run(command[2:], programs, folder)
        parts.append(command + "\n" + "".join(line.rstrip() + "\n" for line in out.splitlines()))
    return "".join(parts)


def main():
    parser = argparse.ArgumentParser(description=__doc__.splitlines()[0])
    parser.add_argument("programs", type=pathlib.Path, help="the folder with the compiled programs")
    parser.add_argument("--update", action="store_true", help="write the output into the files")
    args = parser.parse_args()
    sys.stdout.reconfigure(encoding="utf-8")        # Windows
    wrong = checked = 0
    for source in sorted(p for p in HERE.iterdir() if (p / "main.c").exists()):
        readme = source / "README.md"
        text = readme.read_text(encoding="utf-8") if readme.exists() else ""
        if not BLOCK.search(text):
            print(f"{source.name}/README.md does not show how to use the program")
            wrong += 1
            continue
        with tempfile.TemporaryDirectory() as temp:
            folder = pathlib.Path(temp) / source.name
            shutil.copytree(source, folder)

            def check(match):
                nonlocal wrong, checked
                real = real_block(match["body"], args.programs.resolve(), folder)
                checked += 1
                if real != match["body"] and not args.update:
                    wrong += 1
                    print(f"{source.name}/README.md says\n{match['body']}\nbut it is\n{real}")
                return f"{match['fence']}console\n{real}{match['fence']}"

            new = BLOCK.sub(check, text)
        if args.update and new != text:
            readme.write_text(new, encoding="utf-8", newline="\n")
            print(f"{source.name}/README.md was updated")
    print(f"{checked} examples, {wrong} wrong")
    return 1 if wrong else 0


if __name__ == "__main__":
    sys.exit(main())
