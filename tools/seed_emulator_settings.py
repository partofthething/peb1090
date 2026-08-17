#!/usr/bin/env python3
"""Write settings straight into the emulator's localStorage.

The real settings page is a data: URI, and browsers refuse to navigate to those
at the top level, so `pebble emu-app-config` cannot show it. This pokes the same
values into the store the phone-side JS reads, which is enough to exercise the
app in the emulator:

    pebble kill
    ./tools/seed_emulator_settings.py --server http://localhost:8080 \
        --lat 47.6062 --lon -122.3321
    pebble install --emulator emery

Run `pebble kill` first: pypkjs holds the database open while it runs.
"""

import argparse
import dbm.dumb
import json
import os
import sys

STORAGE_KEY = "peb1090-settings"
RECEIVER_CACHE_KEY = "peb1090-receiver-cache"
UUID = "57a35f0f-c7cc-4b55-8733-42ba6f2e3932"
SDK_ROOT = os.path.expanduser("~/.local/share/pebble-sdk")


def store_path(sdk_version, platform):
    return os.path.join(SDK_ROOT, sdk_version, platform, "localstorage", UUID)


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--sdk", default="4.33.1")
    parser.add_argument("--platform", default="emery")
    parser.add_argument("--server", default="http://localhost:8080")
    parser.add_argument("--lat", type=float, default=None,
                        help="centre on this fixed latitude instead of phone GPS")
    parser.add_argument("--lon", type=float, default=None)
    parser.add_argument("--units", default="mi", choices=["mi", "nm", "km"])
    parser.add_argument("--label", default="flight")
    parser.add_argument("--theme", default="dark", choices=["dark", "light"])
    parser.add_argument("--refresh", type=int, default=5)
    parser.add_argument("--max-aircraft", type=int, default=30)
    parser.add_argument(
        "--receiver-lat",
        type=float,
        default=None,
        help="pre-fill the remembered receiver position, so the boot-time "
        "fallback draws instantly instead of racing the emulator's geolocation",
    )
    parser.add_argument("--receiver-lon", type=float, default=None)
    args = parser.parse_args()

    settings = {
        "serverUrl": args.server,
        "dataPath": "",
        "refreshSec": args.refresh,
        "maxAircraft": args.max_aircraft,
        "units": args.units,
        "labelMode": args.label,
        "theme": args.theme,
        "locationSource": "fixed" if args.lat is not None else "gps",
        "fixedLat": "" if args.lat is None else str(args.lat),
        "fixedLon": "" if args.lon is None else str(args.lon),
        "hideGround": True,
        "maxRange": 0,
        "minAltitude": 0,
        "staleAfterSec": 60,
    }

    path = store_path(args.sdk, args.platform)
    platform_dir = os.path.dirname(os.path.dirname(path))
    if not os.path.isdir(platform_dir):
        print("no emulator state at %s; launch that emulator once first" % platform_dir,
              file=sys.stderr)
        return 1
    os.makedirs(os.path.dirname(path), exist_ok=True)

    with dbm.dumb.open(path, "c") as store:
        store[STORAGE_KEY] = json.dumps(settings)
        if args.receiver_lat is not None and args.receiver_lon is not None:
            cache = {args.server.rstrip("/"): {"lat": args.receiver_lat, "lon": args.receiver_lon}}
            store[RECEIVER_CACHE_KEY] = json.dumps(cache)
            print("remembered receiver at %s,%s" % (args.receiver_lat, args.receiver_lon))
    print("seeded %s\n  %s" % (path, json.dumps(settings)))
    return 0


if __name__ == "__main__":
    sys.exit(main())
