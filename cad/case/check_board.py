HOLES = [(-37.84, 19.07), (40.16, 19.07), (40.16, -22.93), (-37.84, -22.93)]
# key parts in the board frame (mm): name -> (x0, x1, y0, y1)
PARTS = {
    "Body85": (-10.5, 5.5, 8.3, 23.1),     # micro SD slot, opens at +Y
    "Body67": (32.9, 36.4, -24.8, -16.0),  # tactile switch
    "Body112": (28.5, 32.0, -24.8, -16.0), # tactile switch
    "Body13": (18.7, 44.2, -10.9, 7.0),    # ESP32 module
    "Body111": (-41.8, -36.5, -16.4, -6.1),  # P1 JST
    "Body3": (-24.1, 32.9, -23.5, 19.7),   # LCD active area
}


def run(_context: str):
    occ = board_occ()
    check("board_occurrence", occ is not None, "")
    pcb = occ.bRepBodies.itemByName("Body1")
    b = bbox_mm(pcb)
    want = (-41.84, 44.16, -26.93, 23.07, 0.77, 2.33)
    check("pcb_bbox", all(abs(a - w) < 0.02 for a, w in zip(b, want)), str(b))
    found = []
    for f in pcb.faces:
        g = f.geometry
        if g.surfaceType == adsk.core.SurfaceTypes.CylinderSurfaceType and abs(mm(g.radius) - 1.5) < 0.02:
            x, y, _ = to_b(g.origin)
            found.append((x, y))
    for hx, hy in HOLES:
        ok = any(abs(x - hx) < 0.02 and abs(y - hy) < 0.02 for x, y in found)
        check("pcb_hole_%.2f_%.2f" % (hx, hy), ok, "")
    for name, want in PARTS.items():
        b = bbox_mm(occ.bRepBodies.itemByName(name))
        check("part_" + name, all(abs(a - w) < 0.1 for a, w in zip(b[:4], want)), str(b[:4]))
