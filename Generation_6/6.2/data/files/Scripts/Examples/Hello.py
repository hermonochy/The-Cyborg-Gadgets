# name: Hello
# icon: star
"""Prints what the watch knows about itself."""
from watch import clock, system

print("Hello from", system.version())
print("It is", clock.text(), "on", clock.date_text())
if system.battery() is not None:
    print("Battery:", system.battery(), "%")

memory = system.memory()
print("This script uses", memory["script_used"] // 1024, "KB")

for number in range(1, 6):
    print(number, "squared is", number ** 2)
