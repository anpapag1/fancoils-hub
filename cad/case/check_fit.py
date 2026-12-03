PCB = (-41.84, 44.16, -26.93, 23.07)


def check_shell(tub, brd):
    b = bbox_mm(tub)
    want = (-44.14, 46.46, -29.23, 25.37, -7.3, 6.62)
    check("tub_bbox", all(abs(a - w) < 0.05 for a, w in zip(b, want)), str(b))
    check("tub_volume", tub.volume > 0, "%.0f mm3" % (tub.volume * 1000))
    # gap PCB edge -> inner wall, probed at board mid-height Z 1.5 and mid-span
    probes = {
        "+X": [(PCB[1] + d, -2.0, 1.5) for d in (0.25, 0.35)],
        "-X": [(PCB[0] - d, -20.0, 1.5) for d in (0.25, 0.35)],
        "+Y": [(-20.0, PCB[3] + d, 1.5) for d in (0.25, 0.35)],
        "-Y": [(0.0, PCB[2] - d, 1.5) for d in (0.25, 0.35)],
    }
    for side, (near, far) in probes.items():
        ok = (not point_in(tub, *near)) and point_in(tub, *far)
        check("gap_" + side, ok, "free at 0.25, wall at 0.35")
    check("tub_vs_board", interference(tub, brd) == [], str(interference(tub, brd)))


HOLES = [(-37.84, 19.07), (40.16, 19.07), (40.16, -22.93), (-37.84, -22.93)]


def check_posts(tub, brd):
    for hx, hy in HOLES:
        tag = "post_%.2f_%.2f" % (hx, hy)
        sx = -1 if hx > 0 else 1  # probe toward the board centre side
        check(tag + "_material_d7", point_in(tub, hx + sx * 3.3, hy, 0.5) and point_in(tub, hx, hy, -4.2))
        check(tag + "_top_at_0.77", not point_in(tub, hx + sx * 2.5, hy, 0.9))
        check(tag + "_insert_hole", not point_in(tub, hx, hy, 0.0) and not point_in(tub, hx + 1.7, hy, -3.5)
              and point_in(tub, hx + sx * 1.95, hy, -2.0))


def slots(start, n, pitch=3.5):
    return [start + i * pitch for i in range(n)]


def check_openings(tub, brd):
    # SD opening in the bottom (+Y) wall, plus nail scallop
    check("sd_opening", not point_in(tub, -2.5, 24.4, -0.2) and not point_in(tub, 6.3, 24.4, 1.4)
          and point_in(tub, -12.5, 24.4, -0.2) and point_in(tub, -2.5, 23.9, 2.6))
    check("sd_scallop", not point_in(tub, -2.5, 25.0, 2.8) and point_in(tub, -2.5, 24.0, 2.8))
    # vents: (name, probe(center) -> point, solid-between -> point)
    for c in slots(4.5, 11):
        check("vent_top_%.2f" % c, not point_in(tub, c, -28.2, -1.0) and point_in(tub, c + 1.75, -28.2, -1.0))
    for c in slots(-13.5, 7):
        check("vent_left_%.2f" % c, not point_in(tub, 45.4, c, -1.5) and point_in(tub, 45.4, c + 1.75, -1.5))
    for c in slots(13.75, 4):
        check("vent_bottom_%.2f" % c, not point_in(tub, c, 24.4, -1.0) and point_in(tub, c + 1.75, 24.4, -1.0))
    check("vent_rows_end", point_in(tub, 4.5 - 1.75, -28.2, -1.0) and point_in(tub, 45.4, -13.5 - 1.75, -1.5)
          and point_in(tub, 13.75 - 1.75, 24.4, -1.0))
    # wall screws + head proxies
    tm = adsk.fusion.TemporaryBRepManager.get()
    for x, y in ((-30.0, -3.0), (24.0, -3.0)):
        check("wall_hole_%g_%g" % (x, y), not point_in(tub, x + 1.9, y, -6.3) and point_in(tub, x + 2.3, y, -6.3))
        head = tm.createCylinderOrCone(P3(x, y, -5.3), cm(3.75), P3(x, y, -2.7), cm(3.75))
        hits = interference(brd, [head])
        check("wall_head_clear_%g_%g" % (x, y), hits == [], str(hits))
    # wire exit: floor hole + side notch
    check("wire_floor_hole", not point_in(tub, -36.0 + 3.8, -11.0, -6.3) and point_in(tub, -36.0 + 4.3, -11.0, -6.3))
    # P1 JST is a side-entry socket facing -X: a mated plug body (to X -48) must clear the tub
    plug = tm.createBox(adsk.core.OrientedBoundingBox3D.create(P3(-44.92, -11.25, -0.65),
                        adsk.core.Vector3D.create(1, 0, 0), adsk.core.Vector3D.create(0, 1, 0),
                        cm(6.16), cm(10.3), cm(3.5)))
    check("p1_plug_clear", interference(tub, [plug]) == [], str(interference(tub, [plug])))
    check("wire_side_notch", not point_in(tub, -43.1, -11.0, -5.0) and not point_in(tub, -43.1, -9.0, -7.0)
          and point_in(tub, -43.1, -14.0, -5.0) and not point_in(tub, -43.1, -11.0, -2.5)
          and point_in(tub, -43.1, -11.0, 2.5) and point_in(tub, -43.1, -4.5, 0.0))


def run(_context: str):
    tub = body_of("Tub")
    check("tub_exists", tub is not None)
    if tub is None:
        return
    brd = board_occ()
    check_shell(tub, brd)
    if "check_posts" in globals():
        check_posts(tub, brd)
    if "check_openings" in globals():
        check_openings(tub, brd)
