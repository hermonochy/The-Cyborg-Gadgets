# name: Bubble level
# icon: level
"""Shows how far a surface is from level, with the motion sensor."""
import math
from watch import display, motion, system

display.fullscreen()
display.orientation("portrait")
system.keep_awake()
bubble_x = bubble_y = 0

while True:
    x, y, z = motion.acceleration()
    width, height = display.width(), display.height()
    middle_x, middle_y, radius = width // 2, height // 2 - 20, 170
    # One g sideways would be far outside; ten degrees reach the edge.
    target_x = max(-1, min(1, x / 0.17)) * (radius - 36)
    target_y = max(-1, min(1, -y / 0.17)) * (radius - 36)
    bubble_x += (target_x - bubble_x) * 0.25
    bubble_y += (target_y - bubble_y) * 0.25
    tilt = math.degrees(math.atan2(math.sqrt(x * x + y * y), abs(z)))
    color = "green" if tilt < 1 else "accent"

    display.clear("black")
    display.fill_circle(middle_x, middle_y, radius, "dark")
    display.circle(middle_x, middle_y, 44, "gray", 2)
    display.circle(middle_x, middle_y, radius, "gray", 2)
    display.line(middle_x - radius, middle_y, middle_x + radius, middle_y, "gray")
    display.line(middle_x, middle_y - radius, middle_x, middle_y + radius, "gray")
    display.fill_circle(middle_x + bubble_x, middle_y + bubble_y, 34, color)
    display.text("{:.1f}°".format(tilt), middle_x, height - 80, "white", "large", "center")
    display.show()
