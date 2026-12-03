# Edit VALUES, run this, then rebuild Tub and Bezel.
VALUES = {"clr": 0.3, "wall": 2.0}


def run(_context: str):
    set_params(VALUES)
    print("params", {k: param(k) for k in VALUES})
