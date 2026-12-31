#!/usr/bin/env python3
"""Exact times at which the comparator switches in loop_test() of sync.c.

The capacitor sees one source through one resistor, which moves in straight
lines, so its voltage has a formula between two events.
"""
from math import exp

DELAY = 10e-9
R1, R2, C = 10e3, 47e3, 1e-9
G = 1 / R1 + 1 / R2
TAU = C / G


class Source:
    def __init__(self):
        self.t0 = self.t1 = self.v0 = self.v1 = 0.0

    def at(self, t):
        """Value and slope"""
        if t >= self.t1:
            return self.v1, 0.0
        slope = (self.v1 - self.v0) / (self.t1 - self.t0)
        return self.v0 + slope * (t - self.t0), slope

    def move(self, t, volts):
        self.v0 = self.at(t)[0]
        self.t0, self.t1, self.v1 = t, t + DELAY, volts


def solve(end):
    p, z = Source(), Source()
    p.move(0.0, 5.0)
    t = v = 0.0
    latch = target = divider = 0
    events, switches = [], []

    def after(h):
        a, b = p.at(t), z.at(t)
        u, k = ((a[i] / R1 + b[i] / R2) / G for i in (0, 1))
        return u + k * (h - TAU) + (v - u + k * TAU) * exp(-h / TAU)

    def crossed(voltage):
        return voltage <= 2 if target else voltage >= 3

    while t < end:
        later = [e[0] for e in events] + [end]
        later += [s.t1 for s in (p, z) if s.t1 > t]
        step = min(later) - t
        if crossed(after(step)):
            low, high = 0.0, step
            for _ in range(80):
                middle = (low + high) / 2
                if crossed(after(middle)):
                    high = middle
                else:
                    low = middle
            v = after(high)
            t += high
            target = 1 - target
            events.append((t + DELAY, "latch"))
            continue
        v = after(step)
        t = min(later)
        for event in [e for e in events if e[0] <= t]:
            events.remove(event)
            if event[1] == "latch":
                latch = 1 - latch
                switches.append(t)
                p.move(t, 0.0 if latch else 5.0)
                if latch:
                    events.append((t + DELAY, "divider"))
            else:
                divider = 1 - divider
                z.move(t, 5.0 if divider else 0.0)
    return switches


for time in solve(200e-6):
    print("%.9e," % time)
