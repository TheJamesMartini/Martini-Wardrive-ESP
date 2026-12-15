# Turns stick_preview's raw RGB565 frames into PNGs (3x, with a bezel) and one contact sheet.
import sys, os, struct
from PIL import Image, ImageDraw
# stick_preview.py <dir> [W H name ...]: the StickS3's 240x135 set by default, or another screen's size and frames.
d = sys.argv[1]; W, H, S = 240, 135, 3
names = ["splash", "dash_waiting", "dash_wifi", "dash_bt", "dash_cap", "system", "toast", "alert", "shutdown", "ota"]
if len(sys.argv) > 4: W, H, names, S = int(sys.argv[2]), int(sys.argv[3]), sys.argv[4:], 4
tiles = []
for n in names:
    if not os.path.exists(os.path.join(d, n + ".rgb565")): continue
    raw = open(os.path.join(d, n + ".rgb565"), "rb").read()
    im = Image.new("RGB", (W, H))
    px = im.load()
    for i in range(W * H):
        v = struct.unpack(">H", raw[2 * i:2 * i + 2])[0]   # byte-swapped for the wire = big endian
        r, g, b = (v >> 11) << 3, ((v >> 5) & 63) << 2, (v & 31) << 3
        px[i % W, i // W] = (r | r >> 5, g | g >> 6, b | b >> 5)
    im = im.resize((W * S, H * S), Image.NEAREST)
    im.save(os.path.join(d, n + ".png"))
    tiles.append((n, im))
pad = 24
sheet = Image.new("RGB", (2 * (W * S + pad) + pad, ((len(tiles) + 1) // 2) * (H * S + pad + 20) + pad), (40, 40, 44))
dr = ImageDraw.Draw(sheet)
for k, (n, im) in enumerate(tiles):
    x = pad + (k % 2) * (W * S + pad); y = pad + (k // 2) * (H * S + pad + 20)
    dr.text((x, y), n, fill=(200, 200, 200))
    sheet.paste(im, (x, y + 16))
sheet.save(os.path.join(d, "sheet.png"))
