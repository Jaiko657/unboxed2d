#!/usr/bin/env python3
"""Writes docs/reference from the comments in unboxed2d.h, and docs/examples
from examples/. Neither can drift from the code, because they are the code."""
import json
import pathlib
import re

DOCS = pathlib.Path(__file__).parent
ROOT = DOCS.parent

# Section title in the header: page name, title, one line about it.
PAGES = {
    "shapes": ("shapes", "Shapes and surfaces", "ub_shape, ub_surface and the functions that make them."),
    "shapes, no memory": ("collide", "Two shapes", "ub_collide, ub_distance and ub_mass: work on shapes alone, with no memory."),
    "streams": ("bodies", "Streams and bodies", "ub_stream, UB_FIELD, UB_ID and ub_bodies: telling the library where your data is."),
    "joints": ("joints", "Joints", "ub_joint and every kind of joint."),
    "spaces": ("spaces", "Spaces and queries", "ub_space, ub_overlap, ub_nearest, ub_ray, ub_cast and ub_slide."),
    "simulation": ("step", "The step", "ub_scene, ub_step, ub_find_contacts, ub_solve, ub_contact and ub_result."),
}
EXAMPLES = {
    "ecs_platformer": ("ECS platformer", "Sparse sets with generations, a tile map in pixels with y down, one-way ropes and dropping through them."),
    "pool_table": ("Pool table", "One plain array of structs, seen from above, with pockets as sensors and hit sounds."),
    "no_simulation": ("No simulation", "A separate array for every number. Only sliding, neighbours and rays. ub_step is never called."),
}


def prose(comment):
    text = re.sub(r"^/\*+|\*/$", "", comment.strip()).strip()
    lines = [line.strip() for line in text.split("\n")]
    text = re.sub(r"[ \t]*\n(?!\n)", "\n", "\n".join(lines))
    text = text.replace("<", "&lt;")
    return re.sub(r"\b((?:ub|UB)_\w+(?:\.\w+)?)", r"`\1`", text)


def declarations(section):
    """Yields (comment, code) for each top-level thing."""
    lines, i, comment, blank = section.split("\n"), 0, "", True
    while i < len(lines):
        line = lines[i]
        if not line.strip():
            blank, i = True, i + 1
            continue
        start = i
        if line.startswith("/*"):
            while "*/" not in lines[i]:
                i += 1
            i += 1
            comment = "\n".join(lines[start:i])
            blank = True
            continue
        if line.startswith("#if"):
            while not lines[i].startswith("#endif"):
                i += 1
        elif re.match(r"(typedef )?(struct|enum)\b", line) and "{" in line and "}" not in line:
            while not lines[i].startswith("}"):
                i += 1
        elif not line.startswith("#"):
            while not re.search(r";\s*(/\*.*\*/)?\s*$", lines[i]):
                i += 1
        i += 1
        yield comment, "\n".join(lines[start:i]), blank
        comment, blank = "", False


def heading(code):
    found = re.search(r"UB_API .*?\b(ub_\w+)\(", code)
    if found:
        return f"`{found.group(1)}`"
    found = re.match(r"typedef (?:struct|enum)\b.*?(?:\}|\w) ?(ub_\w+);", code, re.S)
    if found:
        return f"`{found.group(1)}`"
    if code.startswith("enum"):
        found = re.search(r"/\* (ub_\w+\.flags)", code.split("\n")[0])
        return f"`{found.group(1) if found else 'ub_surface.flags'}`"
    found = re.search(r"#define (UB_\w+)", code)
    return f"`{found.group(1)}`" if found else None


def main():
    header = (ROOT / "unboxed2d.h").read_text()
    reference = DOCS / "reference"
    examples = DOCS / "examples"
    reference.mkdir(exist_ok=True)
    examples.mkdir(exist_ok=True)
    menu = {"reference": [], "examples": []}

    parts = re.split(r"^/\* -+ (.+?) \*/\n", header, flags=re.M)
    assert parts[1::2] == list(PAGES), f"the header's sections changed: {parts[1::2]}"
    named = set()
    for title, body in zip(parts[1::2], parts[2::2]):
        body = body.split("#ifdef __cplusplus\n}")[0]
        name, page_title, about = PAGES[title]
        blocks = []
        for comment, code, starts_group in declarations(body):
            if re.fullmatch(r"struct ub_\w+;", code):
                continue
            named.update(re.findall(r"UB_API .*?\b(ub_\w+)\(", code))
            if not starts_group and blocks:
                blocks[-1][2] += "\n" + code
            else:
                blocks.append([heading(code), prose(comment) if comment else "", code])
        out = [f"---\ndescription: {json.dumps(about)}\neditLink: false\n---\n\n# {page_title}\n\n{about}\n"]
        for head, text, code in blocks:
            out.append(f"\n## {head}\n\n" + (text + "\n\n" if text else "") + f"```c\n{code}\n```\n")
        (reference / f"{name}.md").write_text("".join(out))
        menu["reference"].append({"text": page_title, "link": f"/reference/{name}", "about": about})

    # A function that is in the header and not in the docs is a bug here.
    missing = set(re.findall(r"^UB_API .*?\b(ub_\w+)\(", header, re.M)) - named
    assert not missing, f"not documented: {missing}"

    index = ["---\ndescription: Every type and function, and the header itself.\neditLink: false\n---\n\n# API reference\n\n",
             "The API is one header, `unboxed2d.h`. These pages are made from it.\n\n"]
    index += [f"- [{m['text']}]({m['link']}): {m['about']}\n" for m in menu["reference"]]
    index.append(f"\n## The whole header\n\n```c\n{header}```\n")
    (reference / "index.md").write_text("".join(index))

    for name, (title, about) in EXAMPLES.items():
        source = (ROOT / "examples" / f"{name}.c").read_text()
        (examples / f"{name}.md").write_text(
            f"---\ndescription: {json.dumps(about)}\neditLink: false\n---\n\n# {title}\n\n{about}\n\n"
            f"Run it with `make build/{name} && build/{name}`.\n\n```c\n{source}```\n")
        menu["examples"].append({"text": title, "link": f"/examples/{name}"})
    (reference / "pages.json").write_text(json.dumps(menu))


main()
