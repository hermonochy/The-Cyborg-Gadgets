# name: Interval timer
# icon: timer
"""Work and rest in turn, with sounds. Goes on in the background if you allow it."""
from watch import app, audio, clock, system, ui

WORK, REST, ROUNDS = 40, 20, 8
left, working, number = WORK, True, 1


def tick():
    global left, working, number
    left -= 1
    if left == 0:
        working = not working
        if working:
            number += 1
        if number > ROUNDS:
            clock.cancel(timer)
            system.notify("Interval timer", "All rounds are done")
            app.exit()
            return
        left = WORK if working else REST
        audio.tone(1200 if working else 600, 400)
        system.vibrate(150)
    elif left <= 3:
        audio.tone(900, 80)
    show()


def show():
    try:
        phase.text("Work" if working else "Rest")
        count.text(left)
        round_label.text("Round {} of {}".format(number, ROUNDS))
        bar.value(left)
    except (OSError, ValueError):
        pass  # The page is closed; the timer goes on.


def go_on():
    try:
        app.background()
    except OSError:
        pass  # Not allowed; it goes on while it is on the screen.


ui.title("Interval timer")
phase = ui.label("Work", "large")
count = ui.label(left, "digits")
bar = ui.bar(left, WORK)
round_label = ui.label("")
ui.button("Go on in the background", go_on, "bell")
show()
timer = clock.every(1000, tick)
app.run()
