"""Write examples/*/data.csv: synthetic data from the true values in examples/README.md."""
import math
import pathlib
import random

HERE = pathlib.Path(__file__).resolve().parent.parent / "examples"


def write(name, header, rows):
    text = "\n".join([",".join(header)] + [",".join(str(v) for v in r) for r in rows])
    (HERE / name / "data.csv").write_text(text + "\n")


rng = random.Random(20261223)

write("exponential-decay", ["x", "y"],
      [(x / 2, round(4 * math.exp(-0.5 * x / 2) + 1 + rng.gauss(0, 0.08), 3)) for x in range(17)])

rows = []
for inhibitor in (0, 1, 3):
    for s in (0.5, 1, 2, 4, 8, 16, 32):
        km = 2.5 * (1 + inhibitor / 1.2)
        rows.append((s, inhibitor, round(10 * s / (km + s) + rng.gauss(0, 0.15), 3)))
write("michaelis-menten", ["substrate", "inhibitor", "rate"], rows)

rows = []
for temp in range(300, 361, 5):
    k = 0.05 * math.exp(-52000 / 8.314462618 * (1 / temp - 1 / 330))
    sd = 0.03 * k
    rows.append((temp, f"{k + rng.gauss(0, sd):.5g}", f"{1 / sd**2:.4g}"))
write("arrhenius", ["temp", "k_obs", "w"], rows)

rows = []
for temp, start, end in ((56, 7.0, 30), (58, 7.4, 16), (60, 7.8, 8), (62, 8.1, 4), (64, 8.4, 2)):
    d = 2 * 10 ** ((60 - temp) / 7)
    for i in range(6):
        t = end * i / 5
        rows.append((f"{temp}C", temp, round(t, 3), round(start - t / d + rng.gauss(0, 0.12), 2)))
write("heat-inactivation", ["run", "temp", "time", "log_count"], rows)

# Its own seed, so that the files above stay as they are.
rng = random.Random(20261224)
write("time-to-failure", ["endurance"], [(round(rng.gammavariate(2.5, 2400 / 2.5)),) for _ in range(120)])
