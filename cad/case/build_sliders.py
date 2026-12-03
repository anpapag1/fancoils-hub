# Switch geometry (board frame, from measure_switches.py):
#   housing bottom Z -3.13, housing Y -23.43..-17.43
#   actuator 1.5 x 3.0, bottom face Z -4.30, centre X 30.21 / 34.61, Y span -21.93..-18.93
# Slider: 3.0 x 1.5 bar in the floor groove (Z -6.3..-4.8), tongue at the +Y end that sits in the pin
# opening (retention), cam at the -Y end: 60 deg ramp, no dwell flat, so the switch spring pushes
# the slider back. At rest the ramp toe sits 0.5 mm on the +Y side of the actuator. The groove end
# stops it after TRAVEL 0.99 mm, with the actuator 0.35 mm pressed while still on the ramp.
SLIDERS = {"Slider A": 30.21, "Slider B": 34.61}
Y_END = 23.27          # +Y end of the bar at rest, 0.1 off the bottom wall
TOE = -18.43
TONGUE = (1.6, 1.2, 1.5)   # width, height, length into the pin opening
RISE, RUN = 1.0, 1.0 / 1.7321   # 60 deg ramp
TOP = 0.3


def section(comp, xc, name):
    pl, s = plane_axis(comp, "y", Y_END, name + " end plane")
    sk = comp.sketches.add(pl); sk.name = name + " bar"
    L = sk.sketchCurves.sketchLines
    L.addTwoPointRectangle(sk_pt(sk, xc - 1.5, Y_END, -6.3), sk_pt(sk, xc + 1.5, Y_END, -4.8))
    body = extrude(comp, profile_by_loops(sk, 1), "%g mm" % (-s * (Y_END - TOE)), NEW, None, name + " bar").bodies.item(0)
    sk = comp.sketches.add(pl); sk.name = name + " tongue"
    w, h, ln = TONGUE
    sk.sketchCurves.sketchLines.addTwoPointRectangle(sk_pt(sk, xc - w / 2, Y_END, -5.55 - h / 2),
                                                     sk_pt(sk, xc + w / 2, Y_END, -5.55 + h / 2))
    extrude(comp, profile_by_loops(sk, 1), "%g mm" % (s * ln), JOIN, body, name + " tongue")
    return body


def cam(comp, body, xc, name):
    pl, _ = plane_axis(comp, "x", xc, name + " cam plane")
    sk = comp.sketches.add(pl); sk.name = name + " cam"
    L = sk.sketchCurves.sketchLines
    pts = [(TOE, -4.8), (TOE + RUN, -4.8 + RISE), (TOE + RUN + TOP, -4.8 + RISE), (TOE + RUN + TOP, -4.8)]
    sp = [sk_pt(sk, xc, y, z) for y, z in pts]
    for i in range(len(sp)):
        L.addByTwoPoints(sp[i], sp[(i + 1) % len(sp)])
    ext = comp.features.extrudeFeatures
    ei = ext.createInput(profile_by_loops(sk, 1), JOIN)
    ei.setSymmetricExtent(VI.createByString("2.4 mm"), True)
    ei.participantBodies = [body]
    ext.add(ei).name = name + " cam"


def run(_context: str):
    for name, xc in SLIDERS.items():
        comp = get_or_new_component(name)
        body = section(comp, xc, name)
        body.name = name
        cam(comp, body, xc, name)
        print("built", name, bbox_mm(body))
