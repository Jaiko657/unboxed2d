"""Put the compiled demo inside the page, so it is one file: build.py wasm page out"""
import base64
import sys

wasm, page, out = sys.argv[1:]
code = base64.b64encode(open(wasm, "rb").read()).decode()
html = open(page, encoding="utf-8").read().replace("@WASM@", code)
open(out, "w", encoding="utf-8").write(html)
