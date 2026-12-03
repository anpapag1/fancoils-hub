SLIDERS = {"Slider A": (30.21, "Body112"), "Slider B": (34.61, "Body67")}
TRAVEL = 0.99   # mm along -Y from rest to the hard stop (groove end)
PRESS = (0.30, 0.40)   # target actuator press depth at the stop (switch travel ~0.25 + 0.1)


def moved_copy(body, dy=0.0, dz=0.0):
    tm = adsk.fusion.TemporaryBRepManager.get()
    c = tm.copy(body)
    v = adsk.core.Vector3D.create(0, cm(dy), cm(dz))
    v.transformBy(frame()[0])
    m = adsk.core.Matrix3D.create()
    m.translation = v
    tm.transform(c, m)
    return c


def depth(a, b):
    """Z span (mm) of the overlap of a and b, 0 if none."""
    tm = adsk.fusion.TemporaryBRepManager.get()
    t = tm.copy(a)
    tm.booleanOperation(t, tm.copy(b), adsk.fusion.BooleanTypes.IntersectionBooleanType)
    if t.volume * 1000 < 0.001:
        return 0.0
    bb = t.boundingBox
    z = sorted([to_b(bb.minPoint)[2], to_b(bb.maxPoint)[2]])
    return z[1] - z[0]


def run(_context: str):
    tub, brd = body_of("Tub"), board_occ()
    for name, (xc, switch) in SLIDERS.items():
        s = body_of(name)
        check(name + "_exists", s is not None)
        if s is None:
            continue
        sw = brd.bRepBodies.itemByName(switch)
        check(name + "_rest_vs_board", interference(brd, [s]) == [], str(interference(brd, [s])))
        check(name + "_rest_vs_tub", interference(tub, [s]) == [], str(interference(tub, [s])))
        d_stop = depth(moved_copy(s, -TRAVEL), sw)
        d_before = depth(moved_copy(s, -(TRAVEL - 0.1)), sw)
        check(name + "_press_depth_at_stop", PRESS[0] <= d_stop <= PRESS[1], "%.3f" % d_stop)
        # still on a steep ramp at the stop (no dwell flat): 0.1 mm more travel adds >= 0.1 mm press (>= 45 deg)
        check(name + "_on_ramp_at_stop", d_stop - d_before >= 0.1, "%.3f -> %.3f" % (d_before, d_stop))
        p = moved_copy(s, -TRAVEL)
        hits = {b.name: v for b in brd.bRepBodies for v in interference([b], [p])}
        check(name + "_pushed_hits_only_switch", list(hits) == [switch], str(hits))
        check(name + "_pushed_vs_tub", interference(tub, [p]) == [], str(interference(tub, [p])))
        check(name + "_hard_stop", interference(tub, [moved_copy(s, -(TRAVEL + 0.1))]) != [])
        # retention: tongue sits in the pin opening; lifting 1.0 mm (needed to leave the groove) collides
        check(name + "_tongue_in_pin_opening", point_in(s, xc, 23.9, -5.55))
        lifted = moved_copy(s, dz=1.0)
        check(name + "_cannot_lift_out", interference(tub, [lifted]) != [] and interference(brd, [lifted]) != [])
        check(name + "_groove", not point_in(tub, xc + 1.6, 0.0, -6.0) and point_in(tub, xc + 1.8, 0.0, -6.0)
              and not point_in(tub, xc + 1.6, 0.0, -5.45))
        check(name + "_pin_opening", not point_in(tub, xc, 24.4, -5.55) and point_in(tub, xc + 1.3, 24.4, -5.55))
