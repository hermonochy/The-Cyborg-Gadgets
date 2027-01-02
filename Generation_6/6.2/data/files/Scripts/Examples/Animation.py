# name: Animation
# icon: flame
"""Moves shapes with the module easing from Scripts/Modules."""
import math
import time
from watch import display

try:
    from easing import between, ease_in_out
except ImportError:  # Copied from the examples without the module.
    def between(first, last, share):
        return first + (last - first) * share

    def ease_in_out(share):
        return share * share * (3 - 2 * share)

start = time.ticks_ms()
while True:
    seconds = time.ticks_diff(time.ticks_ms(), start) / 1000
    width, height = display.width(), display.height()
    display.clear("black")
    share = ease_in_out(abs(seconds % 2 - 1))
    display.fill_circle(between(50, width - 50, share), 70, 36, display.mix("cyan", "pink", share))
    points = []
    for corner in range(10):
        angle = seconds + corner * math.pi / 5
        radius = 120 if corner % 2 == 0 else 55
        points.append((width / 2 + math.cos(angle) * radius, height / 2 + 60 + math.sin(angle) * radius))
    display.fill_polygon(points, "orange")
    display.polygon(points, "yellow", 4)
    display.show()
