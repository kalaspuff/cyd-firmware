"""Writes C++ data files."""

from pathlib import Path

NOTE = "// Made by tools/assets/build.py. Don't edit it: change the tool and run it again.\n"


def numbers(values, per_line=24):
    values = [str(int(v)) for v in values]
    return "\n".join("  " + ",".join(values[i : i + per_line]) + "," for i in range(0, len(values), per_line))


def array(ctype, name, values, per_line=24):
    return f"const {ctype} {name}[] = {{\n{numbers(values, per_line)}\n}};\n"


class Module:
    """A generated .h and .cpp pair."""

    def __init__(self, name, about):
        self.name, self.about = name, about
        self.public, self.private, self.defs = [], [], []
        self.bytes = 0

    def data(self, ctype, name, values, size, per_line=24):
        values = list(values)
        self.private.append(array(ctype, name, values, per_line))
        self.bytes += len(values) * size
        return name

    def records(self, ctype, name, values, size, per_line=8):
        lines = "\n".join("  " + ", ".join(values[i : i + per_line]) + "," for i in range(0, len(values), per_line))
        self.private.append(f"const {ctype} {name}[] = {{\n{lines}\n}};\n")
        self.bytes += len(values) * size
        return name

    def define(self, declaration, value, size, note=""):
        self.public.append(f"extern const {declaration};" + (f"  // {note}" if note else ""))
        self.defs.append(f"const {declaration} = {value};")
        self.bytes += size

    def write(self, out: Path):
        head = f"{NOTE}// {self.about}\n"
        (out / f"{self.name}.h").write_text(
            f'{head}#pragma once\n\n#include "assets/assets.h"\n\nnamespace assets {{\n\n'
            + "\n".join(self.public)
            + "\n\n}  // namespace assets\n"
        )
        (out / f"{self.name}.cpp").write_text(
            f'{head}#include "assets/{self.name}.h"\n\nnamespace assets {{\nnamespace {{\n\n'
            + "\n".join(self.private)
            + "\n}  // namespace\n\n"
            + "\n".join(self.defs)
            + "\n\n}  // namespace assets\n"
        )
