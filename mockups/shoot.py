#!/usr/bin/env python3
"""Screenshot every .screen in an HTML mockup file to PNGs (needs playwright; see README).
usage: shoot.py FILE.html OUTDIR"""
import os, sys
from playwright.sync_api import sync_playwright
src, out = os.path.abspath(sys.argv[1]), sys.argv[2]
os.makedirs(out, exist_ok=True)
with sync_playwright() as p:
    b = p.chromium.launch()
    pg = b.new_page(viewport={"width": 760, "height": 600})
    pg.goto("file://" + src)
    pg.wait_for_timeout(500)
    shots = pg.query_selector_all(".screen")
    for i, el in enumerate(shots, 1):
        el.screenshot(path=os.path.join(out, "%02d.png" % i))
    print(len(shots), "screens ->", out)
    b.close()
