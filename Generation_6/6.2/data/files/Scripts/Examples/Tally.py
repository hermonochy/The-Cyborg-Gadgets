# name: Tally
# icon: list
"""Counts several things and remembers them."""
import json
from watch import app, ui

names = json.loads(app.load("names", '["Laps", "Coffee"]'))
counts = json.loads(app.load("counts", "{}"))


def save():
    app.save("names", json.dumps(names))
    app.save("counts", json.dumps(counts))


def change(name, step):
    counts[name] = max(0, counts.get(name, 0) + step)
    save()
    labels[name].text(counts[name])


def add():
    name = ui.ask("Count what?")
    if name and name not in names:
        names.append(name)
        save()
        build()


def clear():
    if ui.confirm("Start again?", "All counts go back to zero."):
        counts.clear()
        save()
        build()


def build():
    global labels
    labels = {}
    ui.clear()
    for name in names:
        ui.label(name)
        row = ui.row()
        ui.button("", lambda name=name: change(name, -1), "minus", parent=row)
        labels[name] = ui.label(counts.get(name, 0), "large", parent=row)
        ui.button("", lambda name=name: change(name, 1), "plus", parent=row)
    ui.button("Add", add, "plus")
    ui.button("Reset", clear, "refresh")


ui.title("Tally")
build()
app.run()
