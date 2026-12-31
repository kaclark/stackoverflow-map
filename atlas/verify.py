import sys
from pathlib import Path

import numpy as np

base = Path(sys.argv[1])
p = np.memmap(
    base / "points.dat",
    dtype=[
        ("code", "<u4"),
        ("offset", "<u4"),
        ("id", "<u4"),
        ("x", "<u2"),
        ("y", "<u2"),
        ("term", "<u2"),
        ("a", "<u2"),
    ],
    mode="r",
)
idx = np.memmap(base / "lookup.dat", dtype="<u4", mode="r")
assert len(p) == 24152540 and np.count_nonzero(idx) == len(p)
assert (p["code"][1:] >= p["code"][:-1]).all()
assert p["a"].sum() == 36082049 and p["term"].max() == 2400
assert p["offset"].max() < (base / "titles.dat").stat().st_size
for i in range(0, len(p), 500000):
    z = p[i : i + 500000]
    assert (idx[z["id"]] == np.arange(i + 1, i + len(z) + 1)).all()
print(
    "All IDs, spatial order, totals and index bounds checked. Matched terms",
    100 * np.mean(p["term"] != 2400),
)
