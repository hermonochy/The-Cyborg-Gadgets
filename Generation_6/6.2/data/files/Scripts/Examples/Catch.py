# name: Catch
# icon: game
"""A small game: catch the falling stars with the finger. Every tenth star makes them faster."""
import random
import time
from watch import app, audio, display, touch, ui

display.fullscreen()
display.scale(2)
width, height = display.width(), display.height()
best = app.load("best", 0)


def play():
    basket = width // 2
    stars = []
    score, lives, wait = 0, 3, 0
    before = time.ticks_ms()
    while lives > 0:
        now = time.ticks_ms()
        step = min(50, time.ticks_diff(now, before)) / 1000
        before = now
        if touch.is_down():
            basket += (touch.position()[0] - basket) * min(1, step * 18)
        speed = 60 + score // 10 * 15
        wait -= step
        if wait <= 0:
            stars.append([random.randint(12, width - 12), -8])
            wait = 60 / speed
        for star in stars:
            star[1] += speed * step
        for star in stars[:]:
            if star[1] > height - 24 and abs(star[0] - basket) < 22:
                stars.remove(star)
                score += 1
                audio.tone(600 + score % 10 * 60, 60, 0.3)
            elif star[1] > height:
                stars.remove(star)
                lives -= 1
                audio.tone(180, 200, 0.4)
        display.clear(0x060A18)
        for x, y in stars:
            display.fill_polygon([(x, y - 8), (x + 3, y - 2), (x + 8, y), (x + 3, y + 3), (x, y + 8), (x - 3, y + 3), (x - 8, y), (x - 3, y - 2)], "yellow")
        display.fill_rect(int(basket) - 20, height - 16, 40, 8, "accent", 4)
        # The corners of the screen are round, so nothing is written there.
        display.text(score, width // 2 - 20, 6, "white", "small", "right")
        for life in range(lives):
            display.fill_circle(width // 2 + life * 12, 15, 4, "red")
        display.show()
    return score


while True:
    score = play()
    if score > best:
        best = score
        app.save("best", best)
    if not ui.confirm("{} stars".format(score), "Best: {}. Play again?".format(best)):
        break
