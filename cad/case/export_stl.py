import os

OUT = "C:/Projects/Personal/CYD/cad/export"
PARTS = {"Tub": "tub", "Bezel": "bezel", "Slider A": "slider_a", "Slider B": "slider_b"}


def run(_context: str):
    os.makedirs(OUT, exist_ok=True)
    em = design().exportManager
    for comp, fname in PARTS.items():
        body = body_of(comp)
        path = OUT + "/" + fname + ".stl"
        opt = em.createSTLExportOptions(body, path)
        opt.meshRefinement = adsk.fusion.MeshRefinementSettings.MeshRefinementHigh
        opt.isBinaryFormat = True
        em.execute(opt)
        check("export_" + fname, os.path.exists(path) and os.path.getsize(path) > 1000,
              "%s %d bytes" % (path, os.path.getsize(path) if os.path.exists(path) else 0))
