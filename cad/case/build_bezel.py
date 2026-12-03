WIN = (-24.6, 33.4, -24.0, 20.2)
BLOCKS = [(36.2, 44.36), (-42.04, -33.8)]
BLOCK_Y = (-8.0, 4.0)
BLOCK_Z0 = 2.48   # 0.15 short of the PCB front: the tub rim is the only Z datum


def top_face(body, z):
    for f in body.faces:
        if f.geometry.surfaceType == adsk.core.SurfaceTypes.PlaneSurfaceType \
                and abs(mm(f.pointOnFace.z) - z) < 0.01 and f.geometry.normal.z > 0.9:
            return f
    raise RuntimeError("no top face at %g" % z)


def run(_context: str):
    comp = get_or_new_component("Bezel")
    clr, wall, fit, st, rab = (param(n) for n in ("clr", "wall", "fit", "skirt_t", "rabbet"))
    zin = z_top()
    zfront = zin + param("bezel_t")
    out_off = clr + wall + fit + st - rab
    in_off = clr + wall - rab + fit
    base = plane_at(comp, "6.42 mm + glass_gap"); base.name = "Bezel inner"
    # front plate
    sk = comp.sketches.add(base); sk.name = "Bezel plate"
    rounded_rect(sk, outline(out_off), CORNER_R + out_off - clr - wall, zin)
    body = extrude(comp, profile_by_loops(sk, 1), "bezel_t", NEW, None, "Bezel plate").bodies.item(0)
    body.name = "Bezel"
    # skirt
    sk = comp.sketches.add(base); sk.name = "Skirt"
    rounded_rect(sk, outline(out_off), CORNER_R + out_off - clr - wall, zin)
    rounded_rect(sk, outline(in_off), CORNER_R + in_off - clr - wall, zin)
    extrude(comp, profile_by_loops(sk, 2), "-(skirt_h - fit)", JOIN, body, "Skirt")
    # window
    sk = comp.sketches.add(base); sk.name = "Window"
    rounded_rect(sk, WIN, 0, zin)
    extrude(comp, profile_by_loops(sk, 1), "bezel_t", CUT, body, "Window")
    # edge finish: outer fillet, window chamfer
    tf = top_face(body, zfront)
    outer, inner = adsk.core.ObjectCollection.create(), adsk.core.ObjectCollection.create()
    for lp in tf.loops:
        for e in lp.edges:
            (outer if lp.isOuter else inner).add(e)
    co = comp.features.chamferFeatures.createInput2()
    co.chamferEdgeSets.addEqualDistanceChamferEdgeSet(outer, VI.createByString("1 mm"), True)
    comp.features.chamferFeatures.add(co).name = "Front chamfer"
    ci = comp.features.chamferFeatures.createInput2()
    ci.chamferEdgeSets.addEqualDistanceChamferEdgeSet(inner, VI.createByString("1 mm"), False)
    comp.features.chamferFeatures.add(ci).name = "Window chamfer"
    # clamp blocks
    pl = plane_at(comp, "%g mm" % BLOCK_Z0); pl.name = "Block base"
    sk = comp.sketches.add(pl); sk.name = "Clamp blocks"
    for x0, x1 in BLOCKS:
        rounded_rect(sk, (x0, x1, BLOCK_Y[0], BLOCK_Y[1]), 0, BLOCK_Z0)
    extrude(comp, all_profiles(sk), "%g mm" % (zin - BLOCK_Z0), JOIN, body, "Clamp blocks")
    # skirt tabs around the clamp screws, filling the tub rim relief with zero gap
    zsk = zin - (param("skirt_h") - fit)
    rab_face = outline(clr + wall - rab)
    pl = plane_at(comp, "%g mm" % CLAMP_TAB_Z0); pl.name = "Tab base"
    sk = comp.sketches.add(pl); sk.name = "Skirt tabs"
    o = outline(out_off)
    rounded_rect(sk, (rab_face[1], o[1], CLAMP_TAB_Y[0], CLAMP_TAB_Y[1]), 0, CLAMP_TAB_Z0)
    rounded_rect(sk, (o[0], rab_face[0], CLAMP_TAB_Y[0], CLAMP_TAB_Y[1]), 0, CLAMP_TAB_Z0)
    extrude(comp, all_profiles(sk), "%g mm" % (zsk - CLAMP_TAB_Z0 + 0.05), JOIN, body, "Skirt tabs")
    # pilot through the blocks, clearance hole through skirt/tab only, countersink at the outer face
    clamp_through(comp, body, "Clamp pilots", CLAMP_PILOT_D)
    for x_out, d in ((o[1], -1), (o[0], 1)):
        mid = (x_out + rab_face[1 if d < 0 else 0]) / 2
        rect_cut(comp, body, "x", mid, [], abs(x_out - rab_face[1 if d < 0 else 0]) + 0.2, "Clearance %g" % x_out,
                 circles=[(CLAMP_Y, CLAMP_Z, CLAMP_HOLE_D / 2)])
        countersink(comp, body, x_out, d, "Countersink %g" % x_out)
    print("built Bezel", bbox_mm(body))
