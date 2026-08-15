#!/usr/bin/env python3
"""Serve a synthetic aircraft.json so you can develop without your receiver.

Speaks the same shape as readsb / dump1090-fa, on the same path, so the watch
app cannot tell the difference:

    ./tools/fake_feed.py --lat 47.6062 --lon -122.3321 --port 8080

then point the app's Server URL at http://<this machine>:8080
"""

import argparse
import json
import math
import random
import time
from http.server import BaseHTTPRequestHandler, ThreadingHTTPServer

EARTH_RADIUS_M = 6371000.0

AIRLINES = ["UAL", "ASA", "DAL", "AAL", "SWA", "JBU", "QXE", "FDX", "UPS"]

# (type, description, operator), as a receiver with a database would serve them.
# The operators are deliberately the long registered names, because that is what
# the watch has to lay out.
TYPES = [
    ("B738", "BOEING 737-800", "UNITED AIRLINES INC"),
    ("A320", "AIRBUS A-320", "AMERICAN AIRLINES INC"),
    ("B739", "BOEING 737-900", "ALASKA AIRLINES INC"),
    ("A321", "AIRBUS A-321", "DELTA AIR LINES INC"),
    ("E75L", "EMBRAER 175", "SKYWEST AIRLINES INC"),
    ("B77W", "BOEING 777-300ER", "UNITED AIRLINES INC"),
    ("A319", "AIRBUS A-319", "SOUTHWEST AIRLINES CO"),
    ("CRJ9", "BOMBARDIER Regional Jet CRJ-9", "ENDEAVOR AIR INC"),
    ("B763", "BOEING 767-300", "FEDERAL EXPRESS CORP"),
]

# Roughly one aircraft in six, so the helicopter glyph is easy to spot.
HELICOPTER_SHARE = 6
HELICOPTER_TYPES = [
    ("EC35", "EUROCOPTER EC-135", "STAT MEDEVAC"),
    ("R44", "ROBINSON R-44", "PRIVATE OWNER"),
    ("AS50", "AIRBUS HELICOPTERS AS-350", "HELICOPTER SERVICES INC"),
    ("B06", "BELL 206 JetRanger", "METROPOLITAN POLICE DEPT"),
    ("S76", "SIKORSKY S-76", "CORPORATE FLIGHT DEPT"),
    ("H60", "SIKORSKY UH-60 Black Hawk", "UNITED STATES ARMY"),
]
HELICOPTER_CALLSIGNS = ["N911MD", "LIFEFL1", "N4RC", "STAR2", "N58PD", "COPTER5"]


class Aircraft:
    """One aircraft flying a straight line at a constant altitude."""

    def __init__(self, origin_lat, origin_lon, rng):
        self.hex = "%06x" % rng.randrange(0x400000, 0xB00000)
        self.flight = "%s%d" % (rng.choice(AIRLINES), rng.randrange(100, 9999))
        self.registration = "N%d%s%s" % (
            rng.randrange(100, 999),
            rng.choice("ABCDEFGHJKLMNPQRSTUVWXYZ"),
            rng.choice("ABCDEFGHJKLMNPQRSTUVWXYZ"),
        )
        self.is_helicopter = rng.randrange(HELICOPTER_SHARE) == 0
        if self.is_helicopter:
            self.flight = rng.choice(HELICOPTER_CALLSIGNS)
            self.type, self.desc, self.operator = rng.choice(HELICOPTER_TYPES)
            self.altitude = rng.choice([500, 800, 1200, 1800, 2400])
            self.speed = 60 + rng.randrange(0, 60)
        else:
            self.type, self.desc, self.operator = rng.choice(TYPES)
            self.altitude = rng.choice(
                [1200, 2500, 4800, 7500, 11000, 16000, 24000, 31000, 37000, 41000]
            )
            self.speed = 120 + self.altitude / 100.0 + rng.randrange(-30, 30)

        self.year = str(rng.randrange(1998, 2025))
        # Where the autopilot is taking it, in the 25 ft steps readsb reports.
        self.selected_altitude = int(round((self.altitude + rng.choice([-6000, 0, 6000])) / 25)) * 25
        self.track = rng.randrange(0, 360)
        self.vertical_rate = rng.choice([0, 0, 0, 640, -640, 1600, -1280])
        self.squawk = "%04d" % rng.randrange(1000, 7777)

        # Scatter the initial positions across a 60 km box around the receiver.
        bearing = math.radians(rng.randrange(0, 360))
        distance = rng.uniform(500, 60000)
        self.north = distance * math.cos(bearing)
        self.east = distance * math.sin(bearing)
        self.origin_lat = origin_lat
        self.origin_lon = origin_lon

    def advance(self, seconds):
        metres = self.speed * 0.514444 * seconds
        self.north += metres * math.cos(math.radians(self.track))
        self.east += metres * math.sin(math.radians(self.track))
        self.altitude = max(0, self.altitude + self.vertical_rate * seconds / 60.0)

        # Wrap anything that wanders off so the picture stays busy.
        if abs(self.north) > 90000 or abs(self.east) > 90000:
            self.north = -self.north * 0.9
            self.east = -self.east * 0.9

    def to_json(self):
        lat = self.origin_lat + math.degrees(self.north / EARTH_RADIUS_M)
        lon = self.origin_lon + math.degrees(
            self.east / (EARTH_RADIUS_M * math.cos(math.radians(self.origin_lat)))
        )
        return {
            "hex": self.hex,
            "flight": self.flight.ljust(8),
            "r": self.registration,
            "t": self.type,
            "lat": round(lat, 5),
            "lon": round(lon, 5),
            "alt_baro": "ground" if self.altitude < 50 else int(round(self.altitude / 25) * 25),
            "gs": round(self.speed, 1),
            "track": self.track,
            "baro_rate": self.vertical_rate,
            "squawk": self.squawk,
            "category": "A7" if self.is_helicopter else "A3",
            "desc": self.desc,
            "ownOp": self.operator,
            "year": self.year,
            "nav_altitude_mcp": self.selected_altitude,
            "type": "adsb_icao",
            "seen": round(random.uniform(0.1, 3.0), 1),
            "seen_pos": round(random.uniform(0.1, 3.0), 1),
            "rssi": round(random.uniform(-30, -3), 1),
            "messages": random.randrange(100, 50000),
        }


class Fleet:
    def __init__(self, lat, lon, count, seed):
        rng = random.Random(seed)
        self.aircraft = [Aircraft(lat, lon, rng) for _ in range(count)]
        self.updated = time.time()

    def snapshot(self):
        now = time.time()
        elapsed = now - self.updated
        self.updated = now
        for aircraft in self.aircraft:
            aircraft.advance(elapsed)
        return {
            "now": now,
            "messages": 1234567,
            "aircraft": [aircraft.to_json() for aircraft in self.aircraft],
        }


def make_handler(fleet, receiver):
    class Handler(BaseHTTPRequestHandler):
        # Answer on every path a real front-end might use, so the app's
        # auto-detection has something to find.
        def do_GET(self):
            path = self.path.split("?")[0]
            if path.endswith("/data/aircraft.json"):
                payload = fleet.snapshot()
            elif path.endswith("/data/receiver.json"):
                payload = receiver
            else:
                self.send_error(404, "Not Found")
                return
            body = json.dumps(payload).encode()
            self.send_response(200)
            self.send_header("Content-Type", "application/json")
            self.send_header("Content-Length", str(len(body)))
            self.send_header("Access-Control-Allow-Origin", "*")
            self.end_headers()
            self.wfile.write(body)

        def log_message(self, format, *args):  # noqa: A002 - matches the base signature
            print("fake_feed: " + format % args)

    return Handler


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--lat", type=float, default=47.6062)
    parser.add_argument("--lon", type=float, default=-122.3321)
    parser.add_argument("--port", type=int, default=8080)
    parser.add_argument("--count", type=int, default=25)
    parser.add_argument("--seed", type=int, default=1090)
    parser.add_argument(
        "--no-receiver-position",
        action="store_true",
        help="serve receiver.json without lat/lon, like a receiver that has none configured",
    )
    args = parser.parse_args()

    receiver = {"version": "fake", "refresh": 1000, "history": 24}
    if not args.no_receiver_position:
        receiver["lat"] = args.lat
        receiver["lon"] = args.lon

    fleet = Fleet(args.lat, args.lon, args.count, args.seed)
    server = ThreadingHTTPServer(("", args.port), make_handler(fleet, receiver))
    print(
        "fake_feed: %d aircraft around %.4f,%.4f on "
        "http://localhost:%d/data/aircraft.json"
        % (args.count, args.lat, args.lon, args.port)
    )
    server.serve_forever()


if __name__ == "__main__":
    main()
