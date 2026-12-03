CY, CZ = -2.0, 4.5
# per side: skirt outer face x, rabbet (tub rim outer) face x, tub wall mid x, inward direction
SIDES = {"+X": (46.86, 45.66, 45.06, -1), "-X": (-44.54, -43.34, -42.74, 1)}
CSK_D, HOLE_D, CSK_DEPTH = 5.0, 2.9, 1.05


def axis_cyls(body, radius):
    out = []
    for f in body.faces:
        g = f.geometry
        if g.surfaceType == adsk.core.SurfaceTypes.CylinderSurfaceType and abs(mm(g.radius) - radius) < 0.02 \
                and abs(abs(vec_to_b(g.axis)[0]) - 1) < 1e-6:
            _, y, z = to_b(g.origin)
            out.append((round(y, 3), round(z, 3)))
    return out


def run(_context: str):
    tub, bz, brd = body_of("Tub"), body_of("Bezel"), board_occ()
    tm = adsk.fusion.TemporaryBRepManager.get()
    for side, (xs, xr, xw, d) in SIDES.items():
        check("tub_hole_" + side, not point_in(tub, xw, CY + 1.2, CZ) and point_in(tub, xw, CY + 1.8, CZ))
        # countersink in the skirt tab, probed in all four directions around the axis
        x1 = xs + d * 0.16
        ok = True
        for dy, dz in ((1, 0), (-1, 0), (0, 1), (0, -1)):
            ok = ok and not point_in(bz, x1, CY + 2.2 * dy, CZ + 2.2 * dz) and point_in(bz, x1, CY + 2.6 * dy, CZ + 2.6 * dz)
        check("skirt_csk_" + side, ok)
        # countersunk M2.5 head proxy: cone D5.0 -> D2.9 over 1.05, plus D5.0 outward 1.0
        cone = tm.createCylinderOrCone(P3(xs, CY, CZ), cm(CSK_D / 2), P3(xs + d * CSK_DEPTH, CY, CZ), cm(HOLE_D / 2))
        cap = tm.createCylinderOrCone(P3(xs - d * 1.0, CY, CZ), cm(CSK_D / 2), P3(xs, CY, CZ), cm(CSK_D / 2))
        head = [cone, cap]
        check("head_vs_tub_" + side, interference(tub, head) == [], str(interference(tub, head)))
        check("head_vs_board_" + side, interference(brd, head) == [], str(interference(brd, head)))
        check("head_seated_in_bezel_" + side, interference(bz, head) == [], str(interference(bz, head)))
        screw = tm.createCylinderOrCone(P3(xs, CY, CZ), cm(1.25), P3(xs + d * 10.0, CY, CZ), cm(1.25))
        check("screw_proxy_clear_" + side, interference(brd, [screw]) == [], str(interference(brd, [screw])))
        # tab: fills the tub relief with zero gap, absent outside it
        check("tab_" + side, point_in(bz, xs + d * 0.5, CY, 1.7) and point_in(bz, xr - d * 0.05, CY, 1.7)
              and not point_in(bz, xs + d * 0.5, CY - 5.5, 1.7))
        check("tub_relief_" + side, not point_in(tub, xr - d * 0.4, CY, 1.6) and point_in(tub, xr + d * 0.2, CY, 1.6)
              and point_in(tub, xr - d * 0.4, CY - 5.5, 1.6))
    tub_axes = axis_cyls(tub, HOLE_D / 2)
    pilot_axes = axis_cyls(bz, 1.1)
    ok = len(tub_axes) >= 2 and len(pilot_axes) >= 2 and \
        all(abs(y - CY) < 0.05 and abs(z - CZ) < 0.05 for y, z in tub_axes + pilot_axes)
    check("coaxial", ok, "tub %s pilots %s" % (tub_axes, pilot_axes))
