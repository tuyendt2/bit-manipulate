#!/usr/bin/env python3
"""Keep the code in docs/*.md identical to the headers and examples.

A marker names a file and the functions, macros or types to show:
    <!-- code: bbm_bits.h bbm_rotl32 -->
`sync`  rewrites the code block below every marker.
`check` fails if a block is out of date or a link is broken, then compiles and
        runs every other C block that contains an assert().
"""
import os, re, subprocess, sys, tempfile
from pathlib import Path

ROOT = Path(__file__).resolve().parent.parent
PAGES = [ROOT / "README.md", *sorted((ROOT / "docs").glob("*.md"))]
MARKED = re.compile(r"(<!-- code: (\S+) ([^>]+?) -->\n)(?:```c\n.*?^```\n)?", re.S | re.M)
BLOCK = re.compile(r"^```c\n(.*?)^```\n", re.S | re.M)
LINK = re.compile(r"\]\((?!https?:)([^)#]+)(?:#[^)]*)?\)")


def definition(file, name):
    path = ROOT / ("include/bbm" if file.endswith(".h") else "examples") / file
    lines = path.read_text().splitlines()
    n = re.escape(name)
    for i, line in enumerate(lines):
        if re.match(rf"#define {n}\b", line):
            end = i
            while lines[end].endswith("\\"):
                end += 1
        elif re.match(rf"(static|int|enum) .*\b{n}(\(|\[| *=)", line):
            end = i
            while not (lines[end] in ("}", "};") or lines[end].endswith(("; }", "};")) or
                       (lines[end].endswith("; */") and "= {" in line) or ("= {" in line and "};" in lines[end])):
                end += 1
        elif re.search(rf"^(typedef .*)?}} {n};", line):
            end = start = i
            while not lines[start].startswith("typedef"):
                start -= 1
            i = start
        else:
            continue
        return "\n".join(lines[i:end + 1])
    sys.exit(f"{file}: no definition of {name}")


def synced(text):
    def fill(m):
        parts = [definition(m[2], n) for n in m[3].split()]
        out = parts[0]
        for before, part in zip(parts, parts[1:]):
            out += ("\n" if "\n" not in before and "\n" not in part else "\n\n") + part
        return f"{m[1]}```c\n{out}\n```\n"
    return MARKED.sub(fill, text)


def main():
    mode = sys.argv[1] if len(sys.argv) == 2 else ""
    if mode not in ("sync", "check"):
        sys.exit(__doc__)
    problems, snippets = [], []
    for page in PAGES:
        text = page.read_text()
        if mode == "sync":
            page.write_text(synced(text))
            continue
        name = page.relative_to(ROOT)
        if synced(text) != text:
            problems.append(f"{name}: code is out of date, run 'make docs'")
        for target in LINK.findall(text):
            if not (page.parent / target).exists():
                problems.append(f"{name}: broken link {target}")
        for m in BLOCK.finditer(MARKED.sub("", text)):
            if "assert(" in m[1]:
                snippets.append((name, m[1]))
    if snippets:
        src = '#include <assert.h>\n#include <stdio.h>\n#include "bbm.h"\n'
        for i, (name, code) in enumerate(snippets):
            src += f'static void s{i}(void) {{\n#line 1 "{name} snippet {i}"\n{code}}}\n'
        src += "int main(void) {" + "".join(f" s{i}();" for i in range(len(snippets))) + " return 0; }\n"
        with tempfile.TemporaryDirectory() as tmp:
            exe = Path(tmp) / "snippets"
            build = subprocess.run([os.environ.get("CC", "cc"), "-std=c99", "-Wall", "-Wextra", "-Wno-sign-compare", "-fsanitize=undefined",
                                    f"-I{ROOT}/include/bbm", "-xc", "-", "-o", exe], input=src, text=True)
            if build.returncode or subprocess.run([exe]).returncode:
                problems.append("a code example in the docs failed")
    if mode == "check":
        print("\n".join(problems) or f"docs: {len(PAGES)} pages up to date, {len(snippets)} examples passed")
    sys.exit(bool(problems))


main()
