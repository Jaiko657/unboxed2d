#!/usr/bin/env python3
"""Compiles every ```c block in the guide and the README, so that they stay
true. A block may use the names set up in BEFORE. Mark one that is not meant to
compile with ```c no-check."""
import pathlib
import re
import subprocess
import sys
import tempfile

ROOT = pathlib.Path(__file__).parent.parent
BEFORE = """#include "unboxed2d.h"
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
typedef struct Crate { ub_vec2 pos, vel, half; float angle, spin; uint32_t id, generation, flags; ub_surface surface; } Crate;
static Crate crates[100];
static int crate_count;
static ub_shape walls[100];
static int wall_count;
static ub_joint joints[100];
static int joint_count;
static ub_scene scene;
static ub_space level;
static ub_result r;
static float dt = 1.0f / 60;
static uint64_t hero, door;
extern void play_sound( float ), open_door( void );
"""


def blocks(path):
    text = path.read_text()
    for found in re.finditer(r"^```c((?: [^\n]*)?)\n(.*?)^```", text, re.M | re.S):
        if "no-check" not in found.group(1):
            yield text[: found.start()].count("\n") + 1, found.group(2)


failed = count = 0
for path in sorted((ROOT / "docs/guide").glob("*.md")) + [ROOT / "docs/index.md", ROOT / "README.md"]:
    for line, code in blocks(path):
        count += 1
        # Blocks with functions of their own stand at the top level.
        top = re.search(r"^(static |int |void |float )[^;=]*\)\s*\n?\{", code, re.M)
        source = BEFORE + (f'#line {line + 1} "{path.name}"\n{code}' if top else f'void snippet( void )\n{{\n#line {line + 1} "{path.name}"\n{code}}}\n')
        with tempfile.NamedTemporaryFile("w", suffix=".c") as file:
            file.write(source)
            file.flush()
            done = subprocess.run(["cc", "-std=c11", "-Wall", "-Werror", "-Wno-unused", "-fsyntax-only", f"-I{ROOT}", file.name], capture_output=True, text=True)
        if done.returncode:
            failed += 1
            print(done.stderr)
print(f"{count} C blocks, {failed} do not compile")
sys.exit(failed > 0)
