#!/usr/bin/env python3
"""Stands in for glslc and makes the shaders compute as loosely as a phone may.

Vulkan lets a GPU miss the exact result of a division, a root, an exponential, a logarithm or a sine by a little. The
CPU driver that runs the tests hardly does. This compiles as asked and then lets each such operation err by an amount
that is allowed whatever its result is: "up" makes all of them larger in size, "down" makes them smaller, and a number is
a seed with which each one errs its own way.

    ROUNDING=up cmake -S android/native-tests -B build/up -DGLSLC=$PWD/android/native-tests/loose_glslc.py
"""
import os
import re
import shutil
import struct
import subprocess
import sys
import tempfile
import zlib

# How far off, in parts of 2^23. One such part is one unit in the last place of a result just over a power of two and
# nearly two units just below the next one. "Precision and Operation of SPIR-V Instructions" allows 2.5 units for a
# division, 4.5 for a root, which is a division by an inverse root, and 3 or more for an exponential and so for a power.
# Together with the driver's own rounding a division and a root come out just within that. An inverse root may be off by
# 2 units only, and most of that is the driver's already.
DIVISION = 1
PARTS = {"Sqrt": 2, "Length": 2, "Distance": 2, "Normalize": 2, "Exp": 1, "Exp2": 1, "Pow": 1}
# Added instead, because that is what is allowed for a sine, and because a logarithm of about 1 may be off by 2^-21 while
# its value is next to 0. Farther out it may be off by 3 units, which these are not beyond either.
ABSOLUTE = {"Sin": 2.0**-11, "Cos": 2.0**-11, "Log": 2.0**-23, "Log2": 2.0**-22}


def tool(*command):
    done = subprocess.run(command, capture_output=True, text=True)
    if done.returncode:
        sys.exit(f"{' '.join(command)}\n{done.stdout}{done.stderr}")
    return done.stdout


def loosen(lines, shader, rounding):
    """The same program with an error added to the result of every inexact operation."""
    extension = next((m[1] for l in lines if (m := re.match(r'\s*(%\d+) = OpExtInstImport "GLSL.std.450"', l))), None)
    floats = {m[1]: 1 for l in lines if (m := re.match(r"\s*(%\d+) = OpTypeFloat 32", l))}
    scalar = next(iter(floats), None)
    for l in lines:
        if (m := re.match(r"\s*(%\d+) = OpTypeVector (%\d+) (\d)", l)) and m[2] == scalar:
            floats[m[1]] = int(m[3])
    last = max(int(x) for l in lines for x in re.findall(r"%(\d+)\b", l))
    constants, known = [], {}

    def fresh():
        nonlocal last
        last += 1
        return f"%{last}"

    def constant(value, kind):
        if (value, kind) not in known:
            if kind == scalar:
                text = f"OpConstant {kind} {value!r}"
            else:
                text = f"OpConstantComposite {kind}" + f" {constant(value, scalar)}" * floats[kind]
            known[value, kind] = fresh()
            constants.append(f"{known[value, kind]} = {text}")
        return known[value, kind]

    out, first, touched = [], None, 0
    for l in lines:
        if first is None and "OpFunction " in l:
            first = len(out)
        division = re.match(r"\s*(%\d+) = OpFDiv (%\d+) ", l)
        call = re.match(r"\s*(%\d+) = OpExtInst (%\d+) (%\d+) (\w+) ", l)
        parts = offset = 0
        if division and division[2] in floats:
            result, kind, parts = division[1], division[2], DIVISION
        elif call and call[3] == extension and call[2] in floats:
            result, kind, parts, offset = call[1], call[2], PARTS.get(call[4], 0), ABSOLUTE.get(call[4], 0)
        if not parts and not offset:
            out.append(l)
            continue
        touched += 1
        if rounding in ("up", "down"):
            side = 1 if rounding == "up" else -1
        else:
            side = 1 if zlib.crc32(f"{rounding} {shader} {touched} {l}".encode()) & 1 else -1
        exact = fresh()
        out.append(l.replace(f"{result} =", f"{exact} =", 1))
        if parts:
            out.append(f"{result} = OpFMul {kind} {exact} {constant(1.0 + side * parts * 2.0**-23, kind)}")
        else:
            out.append(f"{result} = OpFAdd {kind} {exact} {constant(side * offset, kind)}")
    return out[:first] + constants + out[first:]


def main():
    arguments = sys.argv[1:]
    rounding = os.environ.get("ROUNDING", "up")
    place = arguments.index("-o") + 1
    target, shader = arguments[place], os.path.basename(arguments[-1])
    with tempfile.TemporaryDirectory() as folder:
        exact, text, loose = (os.path.join(folder, name) for name in ("exact.spv", "loose.txt", "loose.spv"))
        arguments[place] = exact
        compiled = subprocess.run([shutil.which("glslc")] + [a for a in arguments if a != "-mfmt=num"])
        if compiled.returncode:
            sys.exit(compiled.returncode)
        lines = tool("spirv-dis", "--raw-id", "--no-color", exact).splitlines()
        with open(text, "w") as f:
            f.write("\n".join(l for l in loosen(lines, shader, rounding) if not l.startswith(";")) + "\n")
        tool("spirv-as", "--target-env", "vulkan1.3", "--preserve-numeric-ids", "-o", loose, text)
        tool("spirv-val", "--target-env", "vulkan1.3", "--scalar-block-layout", loose)
        with open(loose, "rb") as f:
            words = f.read()
    with open(target, "w") as f:
        f.write(",".join(map(str, struct.unpack(f"<{len(words) // 4}I", words))) + "\n")


if __name__ == "__main__":
    main()
