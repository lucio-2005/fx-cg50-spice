# Copy this file and spice.mpy to the calculator, then open this one. It takes
# about 15 seconds and ends with "all passed".
# It leaves two small files, spice_t1.cir and spice_t2.inc.
import spice, math, gc
def near(a, b, tol):
    assert abs(a - b) <= tol, (a, b)
r = spice.run("""RC
V1 in 0 DC 0 AC 1 PULSE(0 1 0 1n 1n 1 2)
R1 in out 1k
C1 out 0 1u
.op
.ac dec 10 1 100k
.tran 10u 5m
""")
print(r)
by = {p.type: p for p in r}
tr = by["Transient Analysis"]; ac = by["AC Analysis"]; op = by["Operating Point"]
print(tr.names(), len(tr), op["v(out)"])
near(tr.at("v(out)", 1e-3), 1 - math.exp(-1), 2e-3)
near(tr["v(in,out)"][-1] + tr["V(OUT)"][-1], 1, 1e-9)
assert len(tr["time"]) == len(tr["v(out)"]) == len(tr)
fc = 1 / (2 * math.pi * 1e-3)
near(ac.at("vdb(out)", fc), -3.01, 0.05); near(ac.at("vp(out)", fc), -45, 0.5)
h = ac["v(out)"][5]; near(abs(h), ac["vm(out)"][5], 1e-12)
mid = ac.at("v(out)", (ac["frequency"][5] + ac["frequency"][6]) / 2)
near(abs(mid - (h + ac["v(out)"][6]) / 2), 0, 1e-12)
assert ac.xlog and not tr.xlog and tr.sweep == "time" and op.sweep == ""
near(tr["i(v1)"][-1], -tr["v(in,out)"][-1] / 1e3, 1e-9)
# parameter sweep in a loop
for R in (100, 1000, 10000):
    p, = spice.run("div\nV1 a 0 10\nR1 a b 1k\nR2 b 0 {}\n".format(R))
    near(p["v(b)"], 10 * R / (R + 1000), 1e-6)
for bad, err in ((lambda: tr["time"], RuntimeError), (lambda: p["v(zz)"], KeyError),
        (lambda: spice.run("x\nQ1 a b c nomodel\n"), RuntimeError),
        (lambda: spice.load("missing.cir"), OSError)):
    try: bad()
    except err as e: print("ok:", err.__name__, str(e)[:60].replace("\n", " "))
    else: raise AssertionError(err)
p, = spice.run("pz\nV1 in 0 AC 1\nR1 in a 50\nL1 a out 1m\nC1 out 0 100n\nR2 out 0 1k\n.pz in 0 out 0 vol pz\n")
print(p, p["pole(1)"]); near(p["pole(1)"].real, -30000, 1); near(abs(p["pole(1)"].imag), 97980, 1)
for i in range(60):
    spice.run("d\nV1 a 0 SIN(0 5 50)\nD1 a b m\nR1 b 0 1k\n.model m d\n.tran 1m 40m\n")
    gc.collect()
seen = []
spice.run("d\nV1 a 0 SIN(0 5 50)\nR1 a 0 1k\n.tran 1m 40m\n", lambda n, what: seen.append((n, what)))
assert len(seen) > 3 and seen[-1][0] > 50 and seen[-1][1] == "Transient Analysis"
def stop(n, what): raise ValueError("stop")
try: spice.run("d\nV1 a 0 SIN(0 5 50)\nR1 a 0 1k\n.tran 1m 40m\n", stop); assert 0
except ValueError: pass
p, = spice.run("ok\nV1 a 0 3\nR1 a 0 1k\n")
assert p["v(a)"] == 3
# a file, with another one inside
with open("spice_t1.cir", "w") as f: f.write("file\nV1 a 0 4\n.include spice_t2.inc\n")
with open("spice_t2.inc", "w") as f: f.write("R1 a b 1k\nR2 b 0 3k\n")
p, = spice.load("spice_t1.cir", progress=None)
near(p["v(b)"], 3, 1e-9)
try: spice.run("no file\nV1 a 0 4\n.include spice_t3.inc\n"); assert 0
except RuntimeError: pass
# only some signals
p, = spice.run("save\nV1 a 0 SIN(0 1 1k)\nR1 a b 1k\nR2 b 0 1k\n.tran 10u 1m\n.save v(b)\n")
assert p.names() == ["time", "v(b)"], p.names()
# only a title
try: spice.run("title"); assert 0
except RuntimeError: pass
print("all passed")
