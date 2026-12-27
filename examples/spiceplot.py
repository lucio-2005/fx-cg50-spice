# Interactive graph of a plot from spice.run():
#   from spiceplot import show
#   show(p) or show(p, ["v(in)", "v(out)"])
# LEFT/RIGHT cursor (SHIFT: faster), UP/DOWN signal, + - zoom, F4 all, EXIT
from math import log
from gint import *

COL = (C_RGB(2, 8, 28), C_RGB(28, 4, 4), C_RGB(0, 17, 6), C_RGB(24, 12, 0),
       C_RGB(18, 2, 22), C_RGB(0, 18, 22))
NAVY = C_RGB(3, 6, 14)
GRAY = C_RGB(20, 20, 20)
X, Y, W, H = 46, 32, 304, 150

def si(v, d=4):
    for p, m in (("G", 1e9), ("M", 1e6), ("k", 1e3), ("", 1), ("m", 1e-3),
                 ("u", 1e-6), ("n", 1e-9), ("p", 1e-12), ("f", 1e-15)):
        if abs(v) >= m * 0.9995:
            return "{:.{}g}{}".format(v / m, d, p)
    return "0" if v == 0 else "{:.3g}".format(v)

def kind(s):
    if s.startswith("vdb") or s.startswith("idb"): return " dB"
    if s.startswith("vp(") or s.startswith("ip("): return " deg"
    if s.startswith("i("): return "A"
    return "V" if s.startswith("v") else ""

def pick(p, names):         # default: up to 4 voltages that change
    if names: return list(names)[:6]
    cx = p.sweep == "frequency" and "noise" not in p.type.lower()
    r = []
    for n in p.names()[1:]:
        if n.startswith("i(") or "#" in n: continue
        if cx and n.startswith("v("): n = "vdb" + n[1:]
        y = p[n]
        if max(y) - min(y) > 1e-9: r.append(n)
        if len(r) == 4: break
    return r or p.names()[1:2]

def label(x, y, s, h, v):
    dtext_opt(x, y, C_BLACK, C_NONE, h, v, s, -1)

def table(p):
    names = p.names()
    top = 0
    while True:
        dclear(C_WHITE)
        drect(0, 0, 395, 14, NAVY)
        dtext(4, 3, C_WHITE, p.type)
        for i in range(top, min(top + 14, len(names))):
            v = p[names[i]]
            if p.sweep: v = v[0]
            dtext(8, 18 + 13 * (i - top), C_BLACK,
                  "{} = {}".format(names[i], v))
        dtext(8, 210, GRAY, "UP/DOWN: scroll   EXIT: back")
        dupdate()
        k = getkey().key
        if k == KEY_EXIT: return
        if k == KEY_DOWN and top + 14 < len(names): top += 1
        if k == KEY_UP and top: top -= 1

def show(p, names=()):
    if not p.sweep or len(p) < 2: return table(p)
    names = pick(p, names)
    t = p[p.sweep]
    ys = []
    for n in names:
        y = p[n]
        ys.append([abs(c) for c in y] if isinstance(y[0], complex) else y)
    units = [kind(n) for n in names]
    xs = [log(v) for v in t] if p.xlog else t
    full = min(xs), max(xs)
    xa, xb = full
    cur = act = 0
    cur = len(xs) // 2
    while True:
        dclear(C_WHITE)
        drect(0, 0, 395, 14, NAVY)
        dtext(4, 3, C_WHITE, p.type)
        kx = (W - 1) / (xb - xa)
        ii = [i for i in range(len(xs)) if xa <= xs[i] <= xb]
        # signals like the first use the left axis, others the right one
        axes = []
        for left in (True, False):
            v = [ys[k] for k in range(len(ys)) if (units[k] == units[0]) == left]
            if not v or not ii:
                axes.append((0, 1))
                continue
            lo = min([min([y[i] for i in ii]) for y in v])
            hi = max([max([y[i] for i in ii]) for y in v])
            d = (hi - lo) * 0.05 or abs(hi) * 0.05 or 1e-12
            axes.append((lo - d, hi + d))
        for i in range(1, 4):
            for q in range(X, X + W, 4): dpixel(q, Y + H * i // 4, GRAY)
            for q in range(Y, Y + H, 4): dpixel(X + W * i // 4, q, GRAY)
        for k in range(len(ys)):
            lo, hi = axes[units[k] != units[0]]
            ky = (H - 1) / (hi - lo)
            y = ys[k]
            px = None
            for i in ii:
                a = X + int((xs[i] - xa) * kx)
                b = Y + H - 1 - int((y[i] - lo) * ky)
                if px is not None and i == last + 1 and a >= px:
                    dline(px, py, a, b, COL[k])
                px, py, last = a, b, i
        drect_border(X - 1, Y - 1, X + W, Y + H, C_NONE, 1, C_BLACK)
        label(X - 3, Y, si(axes[0][1], 3), DTEXT_RIGHT, DTEXT_TOP)
        label(X - 3, Y + H, si(axes[0][0], 3), DTEXT_RIGHT, DTEXT_BOTTOM)
        if len(set(units)) > 1:
            label(X + W + 3, Y, si(axes[1][1], 3), DTEXT_LEFT, DTEXT_TOP)
            label(X + W + 3, Y + H, si(axes[1][0], 3), DTEXT_LEFT,
                  DTEXT_BOTTOM)
        if ii:
            label(X, Y + H + 4, si(t[ii[0]]), DTEXT_LEFT, DTEXT_TOP)
            label(X + W, Y + H + 4, si(t[ii[-1]]), DTEXT_RIGHT, DTEXT_TOP)
        cx = X + int((xs[cur] - xa) * kx)
        if X <= cx < X + W:
            for q in range(Y, Y + H, 2): dpixel(cx, q, C_BLACK)
            lo, hi = axes[units[act] != units[0]]
            cy = Y + H - 1 - int((ys[act][cur] - lo) * (H - 1) / (hi - lo))
            drect(cx - 2, cy - 2, cx + 2, cy + 2, COL[act])
        drect(6, 19, 14, 27, COL[act])
        dtext(20, 19, C_BLACK, "{} = {}{}   at {} = {}".format(names[act],
            si(ys[act][cur]), units[act], p.sweep, si(t[cur])))
        dtext(X, 210, GRAY, "arrows: cursor   + -: zoom   F4: all   EXIT")
        dupdate()
        e = getkey()
        k = e.key
        step = max(1, len(ii) // (10 if e.shift else 60))
        if k == KEY_EXIT: return
        elif k == KEY_LEFT: cur = max(cur - step, 0)
        elif k == KEY_RIGHT: cur = min(cur + step, len(xs) - 1)
        elif k == KEY_DOWN: act = (act + 1) % len(ys)
        elif k == KEY_UP: act = (act - 1) % len(ys)
        elif k == KEY_F4: xa, xb = full
        elif k in (KEY_ADD, KEY_SUB):
            w = (xb - xa) * (0.5 if k == KEY_ADD else 2)
            if w >= full[1] - full[0]: xa, xb = full
            elif len(ii) > 4 or k == KEY_SUB:
                xa = min(max(xs[cur] - w / 2, full[0]), full[1] - w)
                xb = xa + w
