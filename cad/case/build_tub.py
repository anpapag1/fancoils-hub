PARAMS = {"wall": 2.0, "floor_t": 2.0, "bezel_t": 2.0, "clr": 0.3, "glass_gap": 0.2,
          "skirt_t": 1.0, "skirt_h": 3.5, "rabbet": 0.8, "fit": 0.2}


def shell(comp):
    wall, clr, rab, sh = param("wall"), param("clr"), param("rabbet"), param("skirt_h")
    z0 = FLOOR_IN - param("floor_t")
    zt = z_top()
    ext = comp.features.extrudeFeatures
    # outer block
    pl = plane_at(comp, "-5.3 mm - floor_t"); pl.name = "Tub floor outer"
    sk = comp.sketches.add(pl); sk.name = "Tub outline"
    rounded_rect(sk, outline(clr + wall), CORNER_R, z0)
    f = ext.addSimple(profile_by_loops(sk, 1), VI.createByString("5.3 mm + floor_t + 6.42 mm + glass_gap"), NEW)
    f.name = "Tub block"
    body = f.bodies.item(0); body.name = "Tub"
    # inner pocket
    pl = plane_at(comp, "-5.3 mm"); pl.name = "Tub floor inner"
    sk = comp.sketches.add(pl); sk.name = "Tub pocket"
    rounded_rect(sk, outline(clr), CORNER_R - wall, FLOOR_IN)
    ei = ext.createInput(profile_by_loops(sk, 1), CUT)
    ei.setDistanceExtent(False, VI.createByString("5.3 mm + 6.42 mm + glass_gap"))
    ei.participantBodies = [body]
    ext.add(ei).name = "Tub pocket"
    # inner floor fillet
    edges = adsk.core.ObjectCollection.create()
    for fc in body.faces:
        g = fc.geometry
        if g.surfaceType == adsk.core.SurfaceTypes.PlaneSurfaceType and abs(mm(fc.pointOnFace.z) - FLOOR_IN) < 0.01:
            for e in fc.edges:
                edges.add(e)
    fi = comp.features.filletFeatures.createInput()
    fi.edgeSetInputs.addConstantRadiusEdgeSet(edges, VI.createByString("1 mm"), True)
    comp.features.filletFeatures.add(fi).name = "Tub floor fillet"
    # rabbet for the bezel skirt
    pl = plane_at(comp, "6.42 mm + glass_gap - skirt_h"); pl.name = "Rabbet base"
    sk = comp.sketches.add(pl); sk.name = "Rabbet"
    rounded_rect(sk, outline(clr + wall + 2.0), CORNER_R + 2.0, zt - sh)
    rounded_rect(sk, outline(clr + wall - rab), CORNER_R - rab, zt - sh)
    ring = profile_by_loops(sk, 2)
    ei = ext.createInput(ring, CUT)
    ei.setDistanceExtent(False, VI.createByString("skirt_h"))
    ei.participantBodies = [body]
    ext.add(ei).name = "Rabbet"
    return body


def posts(comp, body):
    floor = comp.constructionPlanes.itemByName("Tub floor inner")
    sk = circles_sketch(comp, floor, "Posts", HOLES, POST_D, FLOOR_IN)
    extrude(comp, all_profiles(sk), "5.3 mm + %g mm" % PCB_BACK, JOIN, body, "Posts")
    wall_in = outline(param("clr"))
    sk = comp.sketches.add(floor); sk.name = "Post ribs"
    for x, y in HOLES:
        xw = wall_in[1] + 0.5 if x > 0 else wall_in[0] - 0.5
        a, b = sorted((x, xw))
        sk.sketchCurves.sketchLines.addTwoPointRectangle(sk_pt(sk, a, y - RIB_W / 2, FLOOR_IN),
                                                         sk_pt(sk, b, y + RIB_W / 2, FLOOR_IN))
    extrude(comp, all_profiles(sk), "%g mm" % (RIB_TOP - FLOOR_IN), JOIN, body, "Post ribs")
    pl = plane_at(comp, "%g mm" % PCB_BACK); pl.name = "PCB back"
    sk = circles_sketch(comp, pl, "Insert holes", HOLES, INSERT_D, PCB_BACK)
    extrude(comp, all_profiles(sk), "-%g mm" % INSERT_DEPTH, CUT, body, "Insert holes")


def clamp_holes(comp, body):
    clamp_through(comp, body, "Clamp holes")
    # relief in the tub rim below the rabbet, where the bezel's skirt tab sits
    out = outline(param("clr") + param("wall"))
    rab = param("rabbet")
    z1 = z_top() - param("skirt_h") + 0.1
    for x_out, d in ((out[1], -1), (out[0], 1)):
        rect_cut(comp, body, "x", x_out + d * rab / 2, [(CLAMP_RELIEF_Y[0], CLAMP_RELIEF_Y[1], CLAMP_RELIEF_Z0, z1)],
                 rab, "Clamp relief %g" % x_out)


def openings(comp, body):
    yb = PCB[3] + param("clr") + param("wall") / 2      # bottom wall middle (+Y)
    yt = PCB[2] - param("clr") - param("wall") / 2      # top wall middle (-Y)
    xl = PCB[1] + param("clr") + param("wall") / 2      # left wall middle (+X)
    xr = PCB[0] - param("clr") - param("wall") / 2      # right wall middle (-X)
    yb_out = PCB[3] + param("clr") + param("wall")
    rect_cut(comp, body, "y", yb, [(-11.5, 6.5, -2.0, 1.6)], 3.0, "SD opening")
    rect_cut(comp, body, "y", yb_out, [], 2.0, "SD scallop", circles=[(-2.5, -0.2, 4.0)])
    sl = lambda cs: [(c - 0.8, c + 0.8, -4.0, 2.0) for c in cs]
    rect_cut(comp, body, "y", yt, sl([4.5 + 3.5 * i for i in range(11)]), 3.0, "Vents top")
    rect_cut(comp, body, "y", yb, sl([13.75 + 3.5 * i for i in range(4)]), 3.0, "Vents bottom")
    rect_cut(comp, body, "x", xl, [(c - 0.8, c + 0.8, -4.0, 0.5) for c in [-13.5 + 3.5 * i for i in range(7)]],
             3.0, "Vents left")
    rect_cut(comp, body, "z", FLOOR_IN - param("floor_t") / 2, [], param("floor_t") + 1.0, "Floor holes",
             circles=[(-30.0, -3.0, 2.1), (24.0, -3.0, 2.1), (-36.0, -11.0, 4.0)])
    # wire notch at the floor + opening in front of the side-entry P1 JST socket (plug sticks out here)
    rect_cut(comp, body, "x", xr, [(-13.2, -8.8, -8.0, -3.0), (-17.0, -5.5, -3.5, 1.5)], 3.0, "P1 opening and wire notch")


SLIDER_X = (30.21, 34.61)
GROOVE_W = 3.4
GROOVE_Y = (-19.42, 23.37)   # -Y end is the slider hard stop (TRAVEL 0.99 from rest)


def grooves(comp, body):
    rect_cut(comp, body, "z", -5.8, [(x - GROOVE_W / 2, x + GROOVE_W / 2, GROOVE_Y[0], GROOVE_Y[1]) for x in SLIDER_X],
             1.0, "Groove channel")
    # clear the floor fillet where the slider meets the bottom wall
    rect_cut(comp, body, "z", -4.9, [(x - GROOVE_W / 2, x + GROOVE_W / 2, 21.0, GROOVE_Y[1]) for x in SLIDER_X],
             0.8, "Groove fillet relief")
    yb = PCB[3] + param("clr") + param("wall") / 2
    rect_cut(comp, body, "y", yb, [(x - 1.0, x + 1.0, -6.35, -4.75) for x in SLIDER_X], 3.0, "Pin openings")


def run(_context: str):
    ensure_params(PARAMS)
    comp = get_or_new_component("Tub")
    body = shell(comp)
    for step in ("posts", "clamp_holes", "openings", "grooves"):
        fn = globals().get(step)
        if fn:
            fn(comp, body)
    print("built Tub", bbox_mm(body))
