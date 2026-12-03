import adsk.core
import adsk.fusion

BOARD_OCC = "ESP32_2432S028 (CYD):1"


def cm(v):
    return v / 10.0


def mm(v):
    return v * 10.0


# Board frame "B": the frame every design number is written in (X long edge, Y short edge,
# Z out of the display, +Y = SD edge). Fixed relative to the board component's native frame,
# so the case follows the board wherever its occurrence is placed.
_NATIVE_TO_B = [0.0, 1.0, 0.0, 0.11584295860376347,
                -1.0, 0.0, 0.0, -0.19334295860376374,
                0.0, 0.0, 1.0, 0.0775,
                0.0, 0.0, 0.0, 1.0]
_F = None
_FI = None


def frame():
    """(F, F_inverse): F maps board-frame B (cm) to world (cm)."""
    global _F, _FI
    if _F is None:
        nb = adsk.core.Matrix3D.create()
        nb.setWithArray(_NATIVE_TO_B)
        nb.invert()                                # B -> native
        nb.transformBy(board_occ().transform2)     # native -> world
        _F = nb
        _FI = nb.copy()
        _FI.invert()
    return _F, _FI


def P3(x, y, z):
    """World Point3D for a board-frame point given in mm."""
    p = adsk.core.Point3D.create(cm(x), cm(y), cm(z))
    p.transformBy(frame()[0])
    return p


def to_b(p):
    """World Point3D -> board-frame (x, y, z) in mm."""
    q = p.copy()
    q.transformBy(frame()[1])
    return (mm(q.x), mm(q.y), mm(q.z))


def vec_to_b(v):
    w = v.copy()
    w.transformBy(frame()[1])
    return (w.x, w.y, w.z)


def design():
    return adsk.fusion.Design.cast(adsk.core.Application.get().activeProduct)


def root():
    return design().rootComponent


def board_occ():
    for o in root().occurrences:
        if o.name == BOARD_OCC:
            return o
    return None


def find_occ(name):
    for o in root().occurrences:
        if o.component.name == name:
            return o
    return None


def get_or_new_component(name):
    old = find_occ(name)
    if old is not None:
        old.deleteMe()
    occ = root().occurrences.addNewComponent(adsk.core.Matrix3D.create())
    occ.component.name = name
    return occ.component


def ensure_params(spec):
    ups = design().userParameters
    for k, v in spec.items():
        if ups.itemByName(k) is None:   # never overwrite a value tuned in Fusion
            ups.add(k, adsk.core.ValueInput.createByString("%g mm" % v), "mm", "")


def set_params(spec):
    ups = design().userParameters
    for k, v in spec.items():
        ups.itemByName(k).expression = "%g mm" % v


def param(name):
    return mm(design().userParameters.itemByName(name).value)


def bbox_mm(body):
    """Bounding box in the board frame (mm). Exact for rotations in multiples of 90 deg about Z."""
    b = body.boundingBox
    lo, hi = b.minPoint, b.maxPoint
    pts = [to_b(adsk.core.Point3D.create(x, y, z)) for x in (lo.x, hi.x) for y in (lo.y, hi.y) for z in (lo.z, hi.z)]
    xs, ys, zs = zip(*pts)
    return (round(min(xs), 3), round(max(xs), 3), round(min(ys), 3), round(max(ys), 3),
            round(min(zs), 3), round(max(zs), 3))


def _bodies(x):
    if isinstance(x, adsk.fusion.Occurrence):
        return [b for b in x.bRepBodies]
    if isinstance(x, (list, tuple)):
        return list(x)
    return [x]


def interference(a, b):
    """Overlap volumes (mm^3) between a and b (occurrence, body or list of bodies); touches < 0.01 mm^3 ignored."""
    tm = adsk.fusion.TemporaryBRepManager.get()
    out = []
    for ba in _bodies(a):
        for bb in _bodies(b):
            ia, ib = ba.boundingBox, bb.boundingBox
            if not ia.intersects(ib):
                continue
            t1 = tm.copy(ba)
            t2 = tm.copy(bb)
            tm.booleanOperation(t1, t2, adsk.fusion.BooleanTypes.IntersectionBooleanType)
            v = t1.volume * 1000.0
            if v > 0.01:
                out.append(round(v, 3))
    return out


def check(name, ok, detail=""):
    print(("PASS " if ok else "FAIL ") + name + (" " + str(detail) if detail else ""))


def body_of(comp_name, body_name=None):
    occ = find_occ(comp_name)
    if occ is None:
        return None
    bodies = occ.bRepBodies
    if body_name:
        return bodies.itemByName(body_name)
    return bodies.item(0) if bodies.count else None


def point_in(body, x, y, z):
    """True if the world point (mm) is inside the body."""
    r = body.pointContainment(P3(x, y, z))
    return r == adsk.fusion.PointContainment.PointInsidePointContainment
