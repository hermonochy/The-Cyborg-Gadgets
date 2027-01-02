# name: Finger paint
# icon: palette
"""Paint with a finger. A swipe with a quick stroke changes nothing; tap a colour to use it."""
from watch import app, display, touch

COLORS = ["white", "red", "orange", "yellow", "green", "cyan", "blue", "purple"]
BAR = 44

color = "white"
last = None
width, height = display.width(), display.height()


def palette():
    size = width // len(COLORS)
    for index, name in enumerate(COLORS):
        display.fill_rect(index * size, 0, size, BAR, name)
        if name == color:
            display.rect(index * size + 4, 4, size - 8, BAR - 8, "black", 4)


def press(x, y):
    global color, last
    if y < BAR:
        color = COLORS[min(len(COLORS) - 1, x * len(COLORS) // width)]
        palette()
        last = None
    else:
        last = (x, y)
        display.fill_circle(x, y, 5, color)
    display.show()


def move(x, y):
    global last
    if last and y > BAR:
        display.line(last[0], last[1], x, y, color, 10)
        last = (x, y)
        display.show()


display.clear("black")
palette()
display.show()
touch.on_press(press)
touch.on_move(move)
app.run()
