"""Doxygen reads only comments that begin with /**. This turns the ordinary
comments in front of declarations into such comments, without changing the files."""
import re
import sys

text = open(sys.argv[1], encoding="utf-8").read()


# The introduction at the top of a header describes the file.
def introduction(match):
    body = re.sub(r"^ \* ?", "", match[2], flags=re.M)
    return f"\n/** \\file {match[1]}\n\\verbatim\n{body}\\endverbatim */"


text = re.sub(r"\n/\*\n \* (sc_\w+\.h)\n(.*?) ?\*/", introduction, text, count=1, flags=re.S)
# Section headings are not documentation of the next function.
text = re.sub(r"^/\* =+\n.*?\*/", lambda m: "\n" * m[0].count("\n"), text, flags=re.S | re.M)
text = re.sub(r"^/\* (.*?)\*/", lambda m: "/** " + re.sub(r"([\\\\#<>@])", r"\\\1", m[1]) + "*/",
              text, flags=re.S | re.M)
sys.stdout.reconfigure(encoding="utf-8", newline="\n")
sys.stdout.write(text)
