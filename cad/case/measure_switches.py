def run(_context: str):
    occ = board_occ()
    for b in occ.bRepBodies:
        x0, x1, y0, y1, z0, z1 = bbox_mm(b)
        if x1 > 28.0 and x0 < 37.0 and y0 < -15.0 and y1 > -26.0 and z0 < -1.0:
            print("BODY", b.name, (x0, x1, y0, y1, z0, z1))
            for f in b.faces:
                g = f.geometry
                if g.surfaceType == adsk.core.SurfaceTypes.PlaneSurfaceType and abs(g.normal.z) > 0.99:
                    fb = f.boundingBox
                    a, b2 = to_b(fb.minPoint), to_b(fb.maxPoint)
                    print("  zface %.2f  x[%.2f..%.2f] y[%.2f..%.2f]" % (
                        a[2], min(a[0], b2[0]), max(a[0], b2[0]), min(a[1], b2[1]), max(a[1], b2[1])))
