# Circuit lab: change a part, and SPICE redraws the curve.
# UP/DOWN: choose a part   LEFT/RIGHT: change it   F1-F3: circuit
# F6: full graph with cursor and zoom   EXIT: quit
import gc
from math import log
from gint import *
import spice
from spiceplot import show

NAVY = C_RGB(3, 6, 14)
GRAY = C_RGB(21, 21, 21)
PALE = C_RGB(27, 29, 31)
HOT = C_RGB(28, 5, 3)
SKY = C_RGB(3, 12, 28)
E12 = (10, 12, 15, 18, 22, 27, 33, 39, 47, 56, 68, 82)

def log10(x):
    return log(x) / 2.302585092994046

def value(n):               # n counts E12 steps from 1
    d, i = divmod(n, 12)
    return E12[i] / 10 * 10 ** d

def text(v, unit=""):       # 4700 -> 4.7k
    for p, m in (("M", 1e6), ("k", 1e3), ("", 1), ("m", 1e-3),
                 ("u", 1e-6), ("n", 1e-9), ("p", 1e-12)):
        if abs(v) >= m * 0.9995:
            return "{:.3g}{}{}".format(v / m, p, unit)
    return "0" + unit

# ---- schematic symbols ----

def path(c, *p):
    for i in range(0, len(p) - 2, 2):
        dline(p[i], p[i+1], p[i+2], p[i+3], c)

def res_h(x, y, c):         # 30 wide
    path(c, x, y, x+3, y-5, x+8, y+5, x+13, y-5, x+18, y+5, x+23, y-5,
         x+27, y+5, x+30, y)

def res_v(x, y, c):         # 30 high
    path(c, x, y, x-5, y+3, x+5, y+8, x-5, y+13, x+5, y+18, x-5, y+23,
         x+5, y+27, x, y+30)

def coil(x, y, c):          # 32 wide
    for i in range(4):
        path(c, x+8*i, y, x+8*i+1, y-5, x+8*i+4, y-7, x+8*i+7, y-5,
             x+8*i+8, y)

def cap(x, y, c):           # 30 high
    dline(x, y, x, y+12, c)
    drect(x-8, y+12, x+8, y+13, c)
    drect(x-8, y+17, x+8, y+18, c)
    dline(x, y+18, x, y+30, c)

def source(x, y, c):        # 30 high
    dcircle(x, y+15, 10, C_NONE, c)
    dline(x, y, x, y+5, c)
    dline(x, y+25, x, y+30, c)
    path(c, x-6, y+15, x-3, y+11, x, y+15, x+3, y+19, x+6, y+15)

def ground(x, y):
    dline(x-7, y, x+7, y, C_BLACK)
    dline(x-4, y+3, x+4, y+3, C_BLACK)
    dline(x-1, y+6, x+1, y+6, C_BLACK)

def node(x, y, s):
    drect(x-1, y-1, x+1, y+1, C_BLACK)
    dtext(x-4, y-13, SKY, s)

# ---- the circuits ----
# part: [name, E12 step, lowest, highest, unit]

class Filter:
    title = "RLC low-pass filter"
    ylabel = "gain, dB"
    log = True
    parts = [["R", 21, 0, 48, " ohm"], ["L", -36, -72, -12, "H"],
             ["C", -84, -120, -60, "F"]]
    def netlist(s, v):
        return """RLC
V1 in 0 AC 1
R1 in a {}
L1 a out {}
C1 out 0 {}
.ac dec 30 100 1meg
.save v(out)
""".format(*v)
    def curves(s, p):
        return [(p["vdb(out)"], SKY)]
    def report(s, x, c, v):
        g = c[0][0]
        k = 0
        for i in range(len(g)):
            if g[i] > g[k]: k = i
        cut = "beyond 1 MHz"
        for i in range(1, len(g)):
            if g[i-1] >= -3.01 > g[i]:
                u = (-3.01 - g[i-1]) / (g[i] - g[i-1])
                cut = text(x[i-1] * (x[i] / x[i-1]) ** u, "Hz")
        peak = "none" if g[k] < 0.1 else "{:.1f} dB at {}".format(
            g[k], text(x[k], "Hz"))
        return "-3 dB at " + cut, "Peak: " + peak
    def draw(s, c):
        source(20, 60, C_BLACK)
        path(C_BLACK, 20, 60, 20, 50, 34, 50)
        res_h(34, 50, c[0])
        dline(64, 50, 76, 50, C_BLACK)
        coil(76, 50, c[1])
        path(C_BLACK, 108, 50, 134, 50, 134, 60)
        cap(134, 60, c[2])
        path(C_BLACK, 20, 90, 20, 100, 134, 100, 134, 90)
        ground(77, 101)
        node(134, 50, "out")
        dtext(45, 32, c[0], "R")
        dtext(89, 30, c[1], "L")
        dtext(147, 70, c[2], "C")

class Rectifier:
    title = "Rectifier, 50 Hz"
    ylabel = "volts"
    log = False
    parts = [["C", -52, -84, -36, "F"], ["RL", 36, 12, 60, " ohm"],
             ["Vin", 8, 0, 20, "V"]]
    def netlist(s, v):
        return """Rectifier
V1 in 0 SIN(0 {2} 50)
D1 in out DX
C1 out 0 {0}
R1 out 0 {1}
.model DX D(IS=1e-14 RS=0.5)
.tran 0.5m 60m 0 0.5m
.save v(in) v(out)
""".format(*v)
    def curves(s, p):
        return [(p["v(in)"], GRAY), (p["v(out)"], HOT)]
    def report(s, x, c, v):
        y = c[1][0]
        last = [y[i] for i in range(len(y)) if x[i] > 0.04]
        return ("Output: {:.2f} V peak".format(max(last)),
                "Ripple: " + text(max(last) - min(last), "V"))
    def draw(s, c):
        source(20, 60, c[2])
        path(C_BLACK, 20, 60, 20, 50, 48, 50)
        dpoly([48, 43, 48, 57, 60, 50], C_BLACK, C_BLACK)
        drect(60, 43, 61, 57, C_BLACK)
        path(C_BLACK, 61, 50, 144, 50, 144, 60)
        dline(98, 50, 98, 60, C_BLACK)
        cap(98, 60, c[0])
        res_v(144, 60, c[1])
        path(C_BLACK, 20, 90, 20, 100, 144, 100, 144, 90)
        dline(98, 90, 98, 100, C_BLACK)
        ground(77, 101)
        node(98, 50, "out")
        dtext(36, 70, c[2], "Vin")
        dtext(110, 70, c[0], "C")
        dtext(153, 70, c[1], "RL")

class Amplifier:
    title = "Transistor amplifier"
    ylabel = "volts"
    log = False
    parts = [["RC", 44, 24, 60, " ohm"], ["RE", 36, 24, 48, " ohm"],
             ["Vin", -4, -24, 6, "V"]]
    def netlist(s, v):
        return """Common emitter, 12 V supply
VCC vcc 0 12
V1 in 0 SIN(0 {2} 1k)
C1 in b 10u
R1 vcc b 47k
R2 b 0 10k
RC vcc c {0}
RE e 0 {1}
Q1 c b e QN
.model QN NPN(BF=200 VAF=100)
.tran 20u 2m 0 20u
.save v(in) v(c)
""".format(*v)
    def curves(s, p):
        return [(p["v(in)"], GRAY), (p["v(c)"], HOT)]
    def report(s, x, c, v):
        a, b = c[0][0], c[1][0]
        pp = max(b) - min(b)
        g = "Gain: {:.2f}   swing {:.1f} V".format(
            pp / (max(a) - min(a)), pp)
        if b[0] < 1.3 * v[1] / (v[0] + v[1]) + 1.3 or min(b) < 1.6:
            return g, "Bottom clips: lower RC"
        if max(b) > 11.9:
            return g, "Top clips: lower Vin"
        return g, "Clean, collector at {:.1f} V".format(b[0])
    def draw(s, c):
        dtext(66, 18, C_BLACK, "12 V")
        dline(100, 23, 122, 23, C_BLACK)
        dline(112, 23, 112, 27, C_BLACK)
        res_v(112, 27, c[0])
        path(C_BLACK, 112, 57, 112, 62, 98, 70)
        drect(97, 63, 98, 83, C_BLACK)
        path(C_BLACK, 98, 76, 112, 84, 112, 88)
        dpoly([112, 84, 105, 83, 108, 78], C_BLACK, C_BLACK)
        res_v(112, 88, c[1])
        ground(112, 119)
        dline(112, 60, 140, 60, C_BLACK)
        node(140, 60, "out")
        path(C_BLACK, 20, 80, 20, 73, 52, 73)
        drect(52, 65, 53, 81, C_BLACK)
        drect(57, 65, 58, 81, C_BLACK)
        dline(58, 73, 97, 73, C_BLACK)
        source(20, 80, c[2])
        dline(20, 110, 20, 119, C_BLACK)
        ground(20, 119)
        dtext(124, 37, c[0], "RC")
        dtext(124, 98, c[1], "RE")
        dtext(36, 90, c[2], "Vin")

# ---- screen ----

GX, GY, GW, GH = 206, 34, 184, 134

def nice(a, b):             # round step for about 4 grid lines
    raw = (b - a) / 4
    m = 10 ** int(log10(raw) + 100) / 1e100
    for k in (1, 2, 5, 10):
        if k * m >= raw: return k * m

def graph(ct, x, cs):
    fx = [log10(q) for q in x] if ct.log else x
    x0 = fx[0]
    kx = (GW - 1) / (fx[-1] - x0)
    lo = min([min(c[0]) for c in cs])
    hi = max([max(c[0]) for c in cs])
    if ct.log: lo = max(lo, hi - 80)
    pad = (hi - lo) * 0.06 + 1e-9
    lo -= pad
    hi += pad
    ky = (GH - 1) / (hi - lo)
    base = GY + GH - 1
    st = nice(lo, hi)
    k = int(lo / st) - 1
    while k * st < hi:
        if k * st > lo:
            y = int(base - (k * st - lo) * ky)
            dline(GX, y, GX + GW - 1, y, PALE)
            dtext_opt(GX - 3, y, C_BLACK, C_NONE, DTEXT_RIGHT, DTEXT_MIDDLE,
                      "{:g}".format(k * st), -1)
        k += 1
    marks = [(d, text(10.0 ** d)) for d in range(2, 7)] if ct.log else [
        (x[-1] * i / 4, text(x[-1] * i / 4) if i in (0, 2, 4) else "")
        for i in range(5)]
    for v, s in marks:
        q = int(GX + (v - x0) * kx)
        dline(q, GY, q, base, PALE)
        a = (DTEXT_LEFT if v == marks[0][0] else
             DTEXT_RIGHT if v == marks[-1][0] else DTEXT_CENTER)
        dtext_opt(q, base + 4, C_BLACK, C_NONE, a, DTEXT_TOP, s, -1)
    for ys, col in cs:
        px = py = None
        for i in range(len(ys)):
            q = int(GX + (fx[i] - x0) * kx)
            r = int(base - (ys[i] - lo) * ky)
            if r > base: r = base
            if px is not None:
                dline(px, py, q, r, col)
                dline(px, py - 1, q, r - 1, col)
            px, py = q, r
    drect_border(GX - 1, GY - 1, GX + GW, GY + GH, C_NONE, 1, C_BLACK)
    dtext(GX, GY - 14, C_BLACK, ct.ylabel)
    dtext_opt(GX + GW, GY - 14, C_BLACK, C_NONE, DTEXT_RIGHT, DTEXT_TOP,
              "Hz" if ct.log else "s", -1)

def button(i, s, on):
    x = i * 66 + 2
    drect(x, 210, x + 61, 223, HOT if on else NAVY)
    dtext_opt(x + 31, 217, C_WHITE, C_NONE, DTEXT_CENTER, DTEXT_MIDDLE, s, -1)

def screen(tab, sel, ct, p, err):
    dclear(C_WHITE)
    drect(0, 0, 395, 14, NAVY)
    dtext(4, 3, C_WHITE, "SPICE lab:  " + ct.title)
    v = [value(q[1]) for q in ct.parts]
    ct.draw([HOT if i == sel else C_BLACK for i in range(3)])
    for i in range(3):
        y = 134 + 16 * i
        n, u = ct.parts[i][0], ct.parts[i][4]
        if i == sel:
            drect(4, y - 3, 166, y + 11, PALE)
            dtext(8, y, HOT, "<")
            dtext(156, y, HOT, ">")
        dtext(24, y, HOT if i == sel else C_BLACK, n + " = " + text(v[i], u))
    if p is None:
        dtext(GX, GY, HOT, "Simulation failed")
        dtext(GX, GY + 16, C_BLACK, err[:26])
    else:
        x = p["frequency" if ct.log else "time"]
        cs = ct.curves(p)
        graph(ct, x, cs)
        a, b = ct.report(x, cs, v)
        dtext(4, 190, C_BLACK, a)
        dtext(206, 190, C_BLACK, b)
    for i, s in enumerate(("FILTER", "RECTIF.", "AMP")):
        button(i, s, i == tab)
    button(5, "GRAPH", False)
    dupdate()

def simulate(ct):
    try:
        return spice.run(ct.netlist([value(q[1]) for q in ct.parts]))[0], ""
    except RuntimeError as e:
        return None, str(e)

def pressed():              # waits, then also takes keys pressed meanwhile
    keys = [getkey().key]
    while True:
        e = pollevent()
        if e.type == KEYEV_NONE: return keys
        if e.type == KEYEV_DOWN: keys.append(e.key)

def main():
    circuits = (Filter(), Rectifier(), Amplifier())
    tabs = (KEY_F1, KEY_F2, KEY_F3)
    chosen = [0, 0, 0]
    tab = 0
    fresh = True
    while True:
        ct = circuits[tab]
        if fresh:
            p = None
            gc.collect()
            p, err = simulate(ct)
        screen(tab, chosen[tab], ct, p, err)
        fresh = False
        for k in pressed():
            q = circuits[tab].parts[chosen[tab]]
            if k == KEY_EXIT: return
            elif k == KEY_UP: chosen[tab] = (chosen[tab] - 1) % 3
            elif k == KEY_DOWN: chosen[tab] = (chosen[tab] + 1) % 3
            elif k == KEY_RIGHT and q[1] < q[3]:
                q[1] += 1
                fresh = True
            elif k == KEY_LEFT and q[1] > q[2]:
                q[1] -= 1
                fresh = True
            elif k in tabs:
                tab = tabs.index(k)
                fresh = True
            elif k == KEY_F6 and p is not None and not fresh:
                show(p)

main()
