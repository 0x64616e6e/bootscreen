#!/usr/bin/env python3
import socket
import struct
import sys
import time


def read_exact(sock, size):
    data = bytearray()
    while len(data) < size:
        chunk = sock.recv(size - len(data))
        if not chunk:
            raise RuntimeError("VNC connection closed")
        data.extend(chunk)
    return bytes(data)


keysyms = {
    "esc": 0xff1b,
    "space": 0x20,
    "r": 0x72,
    "p": 0x70,
    "k": 0x6b,
    "enter": 0xff0d,
    "up": 0xff52,
    "down": 0xff54,
}
if len(sys.argv) != 2 or sys.argv[1] not in keysyms:
    raise SystemExit("usage: vnc-key.py " + "|".join(keysyms))
keysym = keysyms[sys.argv[1]]
sock = socket.create_connection(("127.0.0.1", 5900), timeout=10)
sock.sendall(read_exact(sock, 12))
count = read_exact(sock, 1)[0]
types = read_exact(sock, count)
if 1 not in types:
    raise RuntimeError(f"VNC server offers no unencrypted test access: {list(types)}")
sock.sendall(b"\x01")
status = struct.unpack(">I", read_exact(sock, 4))[0]
if status != 0:
    raise RuntimeError(f"VNC security negotiation failed: {status}")
sock.sendall(b"\x01")
server_init = read_exact(sock, 24)
name_len = struct.unpack(">I", server_init[20:24])[0]
read_exact(sock, name_len)
for down in (1, 0):
    sock.sendall(struct.pack(">BBHI", 4, down, 0, keysym))
    time.sleep(0.08)
sock.close()
print(f"sent {sys.argv[1]}")
