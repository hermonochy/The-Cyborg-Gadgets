#!/usr/bin/env python3
"""Writes timezones.csv: UTC moments around every clock change of 2027-2029, with the offset Python's zoneinfo gives."""
import datetime
import pathlib
import re
import sys
import zoneinfo

import tzdata.zoneinfo

root = pathlib.Path(__file__).resolve().parents[2]
zoneinfo.reset_tzpath([str(pathlib.Path(tzdata.zoneinfo.__file__).parent)])  # The same release as the table.
# Starts in April 2027: Cuba stayed on summer time through the winter before, which a repeating rule cannot express.
start, end = (int(datetime.datetime(year, month, 1, tzinfo=datetime.timezone.utc).timestamp()) for year, month in ((2027, 4), (2030, 1)))
lines = []
for zone in re.findall(r'\{"([^"]+)"', (root / "src/services/TimeZoneTable.cpp").read_text()):
    info = zoneinfo.ZoneInfo(zone)
    offset = lambda utc: int(datetime.datetime.fromtimestamp(utc, info).utcoffset().total_seconds())
    moments = [start]
    previous = offset(start)
    for hour in range(start, end, 3600):
        if offset(hour) != previous:
            low, high = hour - 3600, hour
            while high - low > 1:
                middle = (low + high) // 2
                low, high = (middle, high) if offset(middle) == previous else (low, middle)
            moments += [high - 1, high]
            previous = offset(hour)
    lines += [f"{zone},{moment},{offset(moment)}" for moment in moments]
(pathlib.Path(__file__).parent / "timezones.csv").write_text("\n".join(lines) + "\n")
print(len(lines), "cases", file=sys.stderr)
