# shared geometry helpers (prepended after prelude.py)
PCB = (-41.84, 44.16, -26.93, 23.07)
FLOOR_IN = -5.3
GLASS = 6.42
CORNER_R = 4.0
VI = adsk.core.ValueInput
NEW = adsk.fusion.FeatureOperations.NewBodyFeatureOperation
CUT = adsk.fusion.FeatureOperations.CutFeatureOperation
JOIN = adsk.fusion.FeatureOperations.JoinFeatureOperation


def outline(off):
    """PCB outline grown by off (mm): (x0, x1, y0, y1)."""
    return (PCB[0] - off, PCB[1] + off, PCB[2] - off, PCB[3] + off)


def plane_at(comp, z_expr):
    ci = comp.constructionPlanes.createInput()
    ci.setByOffset(comp.xYConstructionPlane, VI.createByString(z_expr))
    return comp.constructionPlanes.add(ci)


def sk_pt(sk, x, y, z):
    return sk.modelToSketchSpace(P3(x, y, z))


def rounded_rect(sk, rect, r, z):
    x0, x1, y0, y1 = rect
    lines = sk.sketchCurves.sketchLines.addTwoPointRectangle(sk_pt(sk, x0, y0, z), sk_pt(sk, x1, y1, z))
    if r <= 0:
        return
    arcs = sk.sketchCurves.sketchArcs
    for i in range(4):
        a, b = lines.item(i), lines.item((i + 1) % 4)
        arcs.addFillet(a, a.endSketchPoint.geometry, b, b.startSketchPoint.geometry, cm(r))


def profile_by_loops(sk, n_loops, biggest=True):
    profs = sorted([p for p in sk.profiles if p.profileLoops.count == n_loops],
                   key=lambda p: p.areaProperties().area, reverse=biggest)
    return profs[0]


def z_top():
    return GLASS + param("glass_gap")


HOLES = [(-37.84, 19.07), (40.16, 19.07), (40.16, -22.93), (-37.84, -22.93)]
PCB_BACK = 0.77
POST_D = 7.0
INSERT_D = 3.6
INSERT_DEPTH = 4.5
RIB_W = 1.2
RIB_TOP = -2.5


def circles_sketch(comp, plane, name, pts, d, z):
    sk = comp.sketches.add(plane); sk.name = name
    for x, y in pts:
        sk.sketchCurves.sketchCircles.addByCenterRadius(sk_pt(sk, x, y, z), cm(d / 2))
    return sk


def all_profiles(sk):
    c = adsk.core.ObjectCollection.create()
    for p in sk.profiles:
        c.add(p)
    return c


def extrude(comp, profiles, dist_expr, op, body, name):
    ext = comp.features.extrudeFeatures
    ei = ext.createInput(profiles, op)
    ei.setDistanceExtent(False, VI.createByString(dist_expr))
    if op != NEW:
        ei.participantBodies = [body]
    f = ext.add(ei)
    f.name = name
    return f




CLAMP_Y, CLAMP_Z = -2.0, 4.5
CLAMP_HOLE_D = 2.9
CLAMP_PILOT_D = 2.2              # M2.5 self-tapping into the bezel blocks
CLAMP_TAB_Y = (-4.8, 0.8)        # bezel skirt tab around the clamp screw
CLAMP_RELIEF_Y = (-5.0, 1.0)     # matching relief in the tub rim
CLAMP_TAB_Z0, CLAMP_RELIEF_Z0 = 1.5, 1.3


def plane_axis(comp, axis, v, name):
    """Construction plane normal to board-frame axis ('x' or 'y') at board coordinate v (mm).
    Returns (plane, s): s = +1 if the plane normal points along +axis in the board frame, else -1."""
    d = adsk.core.Vector3D.create(1, 0, 0) if axis == "x" else adsk.core.Vector3D.create(0, 1, 0)
    d.transformBy(frame()[0])
    world_x = abs(d.x) > 0.99
    if not world_x and abs(d.y) < 0.99:
        raise RuntimeError("board must be rotated in multiples of 90 deg about Z")
    pt = P3(v, 0, 0) if axis == "x" else P3(0, v, 0)
    w = mm(pt.x if world_x else pt.y)
    base = comp.yZConstructionPlane if world_x else comp.xZConstructionPlane
    for sign in (1, -1):
        ci = comp.constructionPlanes.createInput()
        ci.setByOffset(base, VI.createByString("%g mm" % (sign * w)))
        p = comp.constructionPlanes.add(ci)
        o = p.geometry.origin
        if abs(mm(o.x if world_x else o.y) - w) < 1e-3:
            p.name = name
            nb = vec_to_b(p.geometry.normal)
            return p, (1 if (nb[0] if axis == "x" else nb[1]) > 0 else -1)
        p.deleteMe()
    raise RuntimeError("could not place plane " + name)


def clamp_through(comp, body, name, d=None):
    """Hole (default D2.9) on the clamp axis, through everything along board X."""
    d = CLAMP_HOLE_D if d is None else d
    pl, _ = plane_axis(comp, "x", 0.0, name + " plane")
    sk = comp.sketches.add(pl); sk.name = name
    sk.sketchCurves.sketchCircles.addByCenterRadius(sk_pt(sk, 0, CLAMP_Y, CLAMP_Z), cm(d / 2))
    ext = comp.features.extrudeFeatures
    ei = ext.createInput(profile_by_loops(sk, 1), CUT)
    ei.setSymmetricExtent(VI.createByString("120 mm"), True)
    ei.participantBodies = [body]
    ext.add(ei).name = name


def countersink(comp, body, xs, d, name):
    """90 deg countersink, D5.0 at the face x=xs, d = inward direction (+1/-1) along X."""
    pl = plane_at(comp, "%g mm" % CLAMP_Z); pl.name = name + " plane"
    sk = comp.sketches.add(pl); sk.name = name
    y0 = CLAMP_Y
    pts = [(xs - d * 0.5, y0), (xs - d * 0.5, y0 + 3.0), (xs + d * 1.05, y0 + 1.45), (xs + d * 1.05, y0)]
    L = sk.sketchCurves.sketchLines
    sp = [sk_pt(sk, x, y, CLAMP_Z) for x, y in pts]
    axis = L.addByTwoPoints(sp[3], sp[0])
    L.addByTwoPoints(sp[0], sp[1]); L.addByTwoPoints(sp[1], sp[2]); L.addByTwoPoints(sp[2], sp[3])
    rv = comp.features.revolveFeatures
    ri = rv.createInput(profile_by_loops(sk, 1), axis, CUT)
    ri.setAngleExtent(False, VI.createByString("360 deg"))
    ri.participantBodies = [body]
    rv.add(ri).name = name


def rect_cut(comp, body, axis, v, rects, thick, name, circles=()):
    """Cut rectangles (a0, a1, b0, b1) / circles (a, b, r) drawn on a plane normal to axis at v,
    symmetric total length thick. For axis 'y': a=X, b=Z. For axis 'x': a=Y, b=Z. For 'z': a=X, b=Y."""
    if axis == "z":
        p = plane_at(comp, "%g mm" % v); p.name = name + " plane"
    else:
        p, _ = plane_axis(comp, axis, v, name + " plane")

    def W(a, b):
        if axis == "y":
            return (a, v, b)
        if axis == "x":
            return (v, a, b)
        return (a, b, v)
    sk = comp.sketches.add(p); sk.name = name
    for a0, a1, b0, b1 in rects:
        sk.sketchCurves.sketchLines.addTwoPointRectangle(sk_pt(sk, *W(a0, b0)), sk_pt(sk, *W(a1, b1)))
    for a, b, r in circles:
        sk.sketchCurves.sketchCircles.addByCenterRadius(sk_pt(sk, *W(a, b)), cm(r))
    ext = comp.features.extrudeFeatures
    ei = ext.createInput(all_profiles(sk), CUT)
    ei.setSymmetricExtent(VI.createByString("%g mm" % thick), True)
    ei.participantBodies = [body]
    ext.add(ei).name = name
