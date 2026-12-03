WIN = (-24.6, 33.4, -24.0, 20.2)
BLOCKS = {"+X": (36.2, 44.36), "-X": (-42.04, -33.8)}


def run(_context: str):
    bz = body_of("Bezel")
    check("bezel_exists", bz is not None)
    if bz is None:
        return
    tub = body_of("Tub")
    brd = board_occ()
    b = bbox_mm(bz)
    check("bezel_front_8.62", abs(b[5] - 8.62) < 0.02, str(b))
    # plate inner face 0.2 above glass (6.42): solid at 6.70, free at 6.55 (outside blocks, over the glass border)
    check("bezel_inner_face", point_in(bz, 0.0, -25.5, 6.70) and not point_in(bz, 0.0, -25.5, 6.55))
    # window open through the plate, plate present just outside it
    cx, cy = (WIN[0] + WIN[1]) / 2, (WIN[2] + WIN[3]) / 2
    check("window_open", not point_in(bz, cx, cy, 7.6) and not point_in(bz, WIN[0] + 0.1, cy, 7.0)
          and not point_in(bz, WIN[1] - 0.1, cy, 7.0))
    check("window_edges", point_in(bz, WIN[0] - 0.1, cy, 6.8) and point_in(bz, WIN[1] + 0.1, cy, 6.8)
          and point_in(bz, cx, WIN[2] - 0.1, 6.8) and point_in(bz, cx, WIN[3] + 0.1, 6.8))
    check("window_chamfer", not point_in(bz, WIN[0] - 0.5, cy, 8.5) and point_in(bz, WIN[0] - 1.3, cy, 8.5))
    # skirt: material just outside the rabbet, gap of 'fit' to it
    check("skirt", point_in(bz, 46.46 + 0.4 - 0.5, 10.0, 5.0) and not point_in(bz, 46.46 - 0.8 + 0.1, 10.0, 5.0),
          "outer face flush+0.4, inner at rabbet+0.2")
    check("skirt_clears_shoulder", not point_in(bz, 46.0, -2.0, 3.2))
    for side, (x0, x1) in BLOCKS.items():
        xm = (x0 + x1) / 2
        # blocks stop 0.15 short of the PCB front (2.33): bezel datum is the tub rim
        check("block_%s_bottom_2.48" % side, point_in(bz, xm + 1.5 * (1 if side == "+X" else -1), 2.0, 2.55)
              and not point_in(bz, xm, 2.0, 2.43))
        outer = x1 if side == "+X" else x0
        inward = -1 if side == "+X" else 1
        # D2.2 pilot for an M2.5 self-tapping screw, through the block, >= 0.8 floor under it
        check("block_%s_pilot" % side, not point_in(bz, outer + inward * 1.0, -2.0, 4.5)
              and not point_in(bz, outer + inward * 7.5, -2.0, 4.5)
              and point_in(bz, outer + inward * 4.0, -2.0 + 1.3, 4.5)
              and point_in(bz, outer + inward * 4.0, -2.0, 4.5 - 1.1 - 0.5))
    torus = [f for f in bz.faces if f.geometry.surfaceType == adsk.core.SurfaceTypes.TorusSurfaceType]
    check("front_edge_chamfer_not_fillet", len(torus) == 0, "%d torus faces" % len(torus))
    check("bezel_vs_board", interference(bz, brd) == [], str(interference(bz, brd)))
    if tub is not None:
        check("bezel_vs_tub", interference(bz, tub) == [], str(interference(bz, tub)))
