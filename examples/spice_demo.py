# Filter design with SPICE inside Python: find the resistor that puts an
# RC low-pass filter at the cutoff frequency you want.
import spice

def cutoff(R, C):
    ac, = spice.run("""RC low-pass
V1 in 0 AC 1
R1 in out {}
C1 out 0 {}
.ac dec 40 10 1meg
""".format(R, C))
    f = ac["frequency"]
    g = ac["vdb(out)"]
    for i in range(1, len(g)):
        if g[i] < -3.01:
            u = (-3.01 - g[i-1]) / (g[i] - g[i-1])
            return f[i-1] + u * (f[i] - f[i-1])

target = 5000
lo, hi = 100, 100000
for i in range(16):
    R = (lo * hi) ** 0.5
    if cutoff(R, 10e-9) > target:
        lo = R
    else:
        hi = R
print("R =", round(R), "ohm")
