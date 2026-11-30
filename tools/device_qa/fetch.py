# SPDX-License-Identifier: MPL-2.0
"""On the Mac: python3 fetch.py [suite ..]: the QA's out/ from the Move into build/device-qa/out, and a contact sheet
of each suite's screens (in the order they were taken: the files' times), build/device-qa/<suite>.png."""
import glob, os, subprocess, sys
from PIL import Image, ImageDraw

HERE = os.path.dirname(os.path.abspath(__file__))
OUT = os.path.join(HERE, "..", "..", "build", "device-qa")
os.makedirs(OUT, exist_ok=True)
subprocess.run(["scp", "-q", "-r", "-p", "-o", "LogLevel=ERROR", "ableton@move.local:/data/UserData/remotefm1-qa2/out",
                OUT], check=True)
for s in sys.argv[1:]:
    fs = sorted(glob.glob("%s/out/%s-*.pbm" % (OUT, s)), key=lambda p: os.stat(p).st_mtime_ns)
    cols, sc = 4, 3
    W, H, g, lab = 128 * sc, 64 * sc, 10, 16
    rows = (len(fs) + cols - 1) // cols
    im = Image.new("RGB", (cols * (W + g) + g, max(1, rows) * (H + lab + g) + g), (28, 30, 34))
    d = ImageDraw.Draw(im)
    for i, p in enumerate(fs):
        px = "".join(open(p).read().split("\n")[2:66])
        a = Image.new("L", (128, 64))
        a.putdata([255 if c == "1" else 0 for c in px])
        x, y = g + (i % cols) * (W + g), g + (i // cols) * (H + lab + g)
        im.paste(a.resize((W, H), Image.NEAREST).convert("RGB"), (x, y))
        d.text((x, y + H + 2), os.path.basename(p)[len(s) + 1:-4], fill=(230, 190, 90))
    im.save("%s/%s.png" % (OUT, s))
    print("%s/%s.png (%d screens)" % (os.path.abspath(OUT), s, len(fs)))
