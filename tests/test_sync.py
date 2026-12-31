# Copy this file and spice.mpy to the calculator, then open this one. It ends
# with "all passed".
import spice, math, gc, time

def near(a, b, tol):
    assert abs(a - b) <= tol, (a, b)

# RC oscillator: an inverter between 1 V and 2 V, with a 3 V output
OSC = """osc
Vq q 0 0
R1 q a 10k
C1 a 0 100n
.tran 10u 10m
"""
times = []
def inverter(t, v):
    times.append(t)
    return {"Vq": (0 if v[0] else 3, 1e-9)}, None

t0 = time.ticks_ms()
p, = spice.run(OSC, sync=inverter, watch=[("v(a)", 1, 2)])
print("oscillator:", time.ticks_diff(time.ticks_ms(), t0), "ms,", len(p),
    "points,", len(times), "calls")
period = 2e-3 * math.log(2)
assert times[0] == 0 and len(times) > 12
near(times[1], 1e-3 * math.log(3), 5e-3 * period)
for a, b in zip(times[1:], times[3:]):
    near(b - a, period, 5e-3 * period)

# A clock from the returned times, and a value that is None at first. It's also
# called when v(q) crosses a threshold, so it counts periods and not calls.
seen = []
def clock(t, v):
    seen.append((t, v))
    n = int(t / 1e-5 + 1e-6)
    return {"vq": 5 if n & 1 else 0}, (n + 1) * 1e-5
RC = "clock\nVq q 0 1.5\nR1 q a 1k\nC1 a 0 1n\n.tran 1u 100u\n"
p, = spice.run(RC, None, clock, [("v(q)", 1, 2)])
assert seen[0] == (0, (None,)), seen[0]
near(p.at("v(q)", 1.5e-5), 5, 1e-6)
near(p.at("v(q)", 2.5e-5), 0, 1e-6)
assert len(seen) == 20, len(seen)   # 10 edges, and a crossing for each one
assert [v[0] for t, v in seen[1:]] == [0, 0, 1, 1] * 4 + [0, 0, 1], seen

# Mistakes
def fails(error, result, watch=None):
    def sync(t, v):
        if isinstance(result, Exception):
            raise result
        return result
    try:
        spice.run(RC, sync=sync, watch=watch)
    except error as e:
        print("ok:", error.__name__, str(e)[:50].replace("\n", " "))
    else:
        raise AssertionError(error)
fails(KeyError, ({"vnone": 1}, None))
fails(TypeError, (3, None))
fails(ValueError, ({}, None, None))
fails(ValueError, ({"vq": (1, 2, 3)}, None))
fails(RuntimeError, ({}, 0))
fails(RuntimeError, ({}, None), [("v(nope)", 0, 1)])
fails(ValueError, ({}, None), [("v(q)", 2, 1)])
fails(ZeroDivisionError, ZeroDivisionError("mine"))

# Many runs, some stopped half-way
for i in range(20):
    try:
        spice.run(RC, sync=lambda t, v: ({"vq": 1 / (3e-5 - t)}, t + 1e-5))
    except ZeroDivisionError:
        pass
    del times[:]
    spice.run(OSC, sync=inverter, watch=[("v(a)", 1, 2)])
    gc.collect()

# Without sync, everything is as before
p, = spice.run(RC)
near(p.at("v(q)", 5e-5), 1.5, 1e-9)
print("all passed")
