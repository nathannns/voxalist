"""IK EQ-73 dense grid (ik_dense.npz) access: get(**case), sections relative to the default (all bands off / High 0)."""
import json, numpy as np
d = np.load("ik_dense.npz"); F = d["freqs"]; H = d["H"]; CASES = json.loads(str(d["cases"]))
norm = lambda c: json.dumps({k: (float(v) if isinstance(v, (int, float)) and not isinstance(v, bool) else v) for k, v in c.items()}, sort_keys=True)
IDX = {norm(c): i for i, c in enumerate(CASES)}
get = lambda **c: H[IDX[norm(c)]]
M = (F >= 20) & (F <= 20000)
G = [round(-16 + 1.6 * i, 1) for i in range(21)]
