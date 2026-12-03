"""Read the palettes currently stored on the device and bake them in as the defaults in src/ui.cpp."""
import os, re, serial, time

s = serial.Serial(os.environ.get("CYD_PORT", "COM4"), 921600, timeout=0.5)  # set CYD_PORT to your serial port
s.dtr = False; s.rts = False
time.sleep(1.5); s.reset_input_buffer()
s.write(b"Q\n"); time.sleep(0.8)
txt = s.read(2000).decode(errors="replace")
pal = {}
for line in txt.splitlines():
    parts = line.split()
    if parts and parts[0] in ("DARK", "LIGHT"):
        pal[parts[0]] = [int(x, 16) for x in parts[1:]]
assert len(pal.get("DARK", [])) == 15 and len(pal.get("LIGHT", [])) == 15, txt


def fmt(name, vals):
    a = ", ".join("0x%06X" % v for v in vals[:8])
    b = ", ".join("0x%06X" % v for v in vals[8:])
    pad = " " * (len("static const Palette %s = {" % name))
    return "static const Palette %s = {%s,\n%s%s};" % (name, a, pad, b)


p = "src/ui.cpp"
src = open(p, encoding="utf-8").read()
start = src.index("static const Palette DARK_DEF")
end = src.index("static Palette DARK_P = DARK_DEF")
note = ("// Defaults = the colours tuned on the real panel (Settings > Colors). The Figma originals differ because this LCD\n"
        "// shifts colours towards blue/pink; Figma values stay the design reference.\n")
new = note + fmt("DARK_DEF", pal["DARK"]) + "\n" + fmt("LIGHT_DEF", pal["LIGHT"]) + "\n"
src = src[:start] + new + src[end:]
open(p, "w", encoding="utf-8").write(src)
print("baked")
for k in ("DARK", "LIGHT"):
    print(k, " ".join("%06X" % v for v in pal[k]))
