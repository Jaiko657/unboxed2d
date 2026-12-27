#!/usr/bin/env python3
"""After a build: every page has a Markdown twin and llms.txt lists it."""
import pathlib
import sys

docs = pathlib.Path(__file__).parent
dist = docs / ".vitepress/dist"
index = (dist / "llms.txt").read_text()
full = (dist / "llms-full.txt").read_text()
problems = []
for page in sorted(docs.glob("*/*.md")):
    if page.parent.name not in ("guide", "reference", "examples"):
        continue
    url = f"{page.parent.name}/{page.name}"
    if not (dist / url).exists():
        url = f"{page.parent.name}.md"  # an index page
    if not (dist / url).exists():
        problems.append(f"no Markdown for {page.parent.name}/{page.name}")
    elif url not in index:
        problems.append(f"llms.txt does not list {url}")
    if not page.read_text().startswith("---\ndescription: "):
        problems.append(f"{page.name} has no description")
if "ub_step" not in full:
    problems.append("llms-full.txt is missing its contents")
print("\n".join(problems) or f"llms.txt and {index.count('.md')} Markdown pages are in place, llms-full.txt is {len(full) // 1024} KB")
sys.exit(bool(problems))
