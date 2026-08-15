#!/usr/bin/env python3
"""Drive the emulator's touchscreen over QEMU's VNC socket.

The pebble tool can press buttons but has no way to touch the screen, so this
speaks just enough RFB to send pointer events:

    ./tools/emu_touch.py tap 100 120
    ./tools/emu_touch.py drag 60 60 140 170

Coordinates are in watch pixels. Requires the emulator to be running with
--vnc (which is also what `pebble screenshot --vnc` needs).
"""

import argparse
import socket
import struct
import sys
import time

DEFAULT_PORT = 5901


class RfbClient:
    def __init__(self, host, port):
        self.sock = socket.create_connection((host, port), timeout=5)
        self.width, self.height = self._handshake()

    def _recv(self, count):
        data = b""
        while len(data) < count:
            chunk = self.sock.recv(count - len(data))
            if not chunk:
                raise IOError("VNC server closed the connection")
            data += chunk
        return data

    def _handshake(self):
        version = self._recv(12)
        if not version.startswith(b"RFB "):
            raise IOError("not an RFB server: %r" % version)
        self.sock.sendall(version)
        minor = int(version[8:11])

        if minor >= 7:
            count = self._recv(1)[0]
            if count == 0:
                raise IOError("server rejected the connection")
            types = self._recv(count)
            if 1 not in types:
                raise IOError("server requires authentication, which is not supported")
            self.sock.sendall(b"\x01")
        else:
            security = struct.unpack(">I", self._recv(4))[0]
            if security != 1:
                raise IOError("server requires authentication, which is not supported")

        if minor >= 7 or True:
            result = struct.unpack(">I", self._recv(4))[0]
            if result != 0:
                raise IOError("VNC handshake failed")

        self.sock.sendall(b"\x01")  # ClientInit, shared
        header = self._recv(24)
        width, height = struct.unpack(">HH", header[:4])
        name_length = struct.unpack(">I", header[20:24])[0]
        self._recv(name_length)

        # QEMU only treats a client as live once it has asked for the screen,
        # and input from a client it considers idle goes nowhere.
        self.sock.sendall(struct.pack(">BBHi", 2, 0, 1, 0))  # SetEncodings: raw
        self.sock.sendall(struct.pack(">BBHHHH", 3, 0, 0, 0, width, height))
        return width, height

    def pointer(self, x, y, buttons=0):
        self.sock.sendall(struct.pack(">BBHH", 5, buttons, int(x), int(y)))

    def close(self):
        self.sock.close()


def tap(client, x, y, hold=0.12):
    client.pointer(x, y, 0)
    time.sleep(0.05)
    client.pointer(x, y, 1)
    time.sleep(hold)
    # A held press that never moves produces no motion event, and the emulated
    # touch controller latches its coordinates from motion. Nudge within the
    # drag threshold so the position lands without turning the tap into a pan.
    client.pointer(x + 1, y, 1)
    time.sleep(hold)
    client.pointer(x, y, 1)
    time.sleep(hold)
    client.pointer(x, y, 0)
    time.sleep(0.05)


def drag(client, x0, y0, x1, y1, steps=14, hold=0.03):
    client.pointer(x0, y0, 0)
    time.sleep(0.05)
    client.pointer(x0, y0, 1)
    time.sleep(hold)
    for step in range(1, steps + 1):
        client.pointer(
            x0 + (x1 - x0) * step / steps,
            y0 + (y1 - y0) * step / steps,
            1,
        )
        time.sleep(hold)
    client.pointer(x1, y1, 0)
    time.sleep(0.05)


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--host", default="127.0.0.1")
    parser.add_argument("--port", type=int, default=DEFAULT_PORT)
    subparsers = parser.add_subparsers(dest="action", required=True)

    tap_parser = subparsers.add_parser("tap")
    tap_parser.add_argument("x", type=int)
    tap_parser.add_argument("y", type=int)

    drag_parser = subparsers.add_parser("drag")
    drag_parser.add_argument("x0", type=int)
    drag_parser.add_argument("y0", type=int)
    drag_parser.add_argument("x1", type=int)
    drag_parser.add_argument("y1", type=int)

    subparsers.add_parser("info")

    args = parser.parse_args()
    client = RfbClient(args.host, args.port)
    print("framebuffer is %dx%d" % (client.width, client.height))

    if args.action == "tap":
        tap(client, args.x, args.y)
    elif args.action == "drag":
        drag(client, args.x0, args.y0, args.x1, args.y1)
    client.close()
    return 0


if __name__ == "__main__":
    sys.exit(main())
