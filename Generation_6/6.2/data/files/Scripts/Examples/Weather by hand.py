# name: Temperature now
# icon: cloud
"""Fetches the temperature of a place from Open-Meteo and reads the JSON answer."""
import json
from watch import net, ui

if not net.is_connected():
    print("Connect to Wi-Fi first.")
else:
    place = ui.ask("Place", "London")
    if place:
        found = json.loads(net.get("https://geocoding-api.open-meteo.com/v1/search?count=1&name=" + place.replace(" ", "+"))["body"])
        if not found.get("results"):
            print("Nothing is known about", place)
        else:
            spot = found["results"][0]
            answer = net.get("https://api.open-meteo.com/v1/forecast?current=temperature_2m,wind_speed_10m&latitude={}&longitude={}".format(spot["latitude"], spot["longitude"]))
            now = json.loads(answer["body"])["current"]
            print(spot["name"] + ",", spot["country"])
            print(now["temperature_2m"], "°C, wind", now["wind_speed_10m"], "km/h")
