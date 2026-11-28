#!/usr/bin/env python3
import socket
import struct
import sys

from PIL import Image


def read_exact(sock, size):
    data = bytearray()
    while len(data) < size:
        chunk = sock.recv(size - len(data))
        if not chunk:
            raise RuntimeError("VNC connection closed")
        data.extend(chunk)
    return bytes(data)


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
width, height = struct.unpack(">HH", server_init[:4])
name_len = struct.unpack(">I", server_init[20:24])[0]
name = read_exact(sock, name_len).decode("utf-8", "replace")
pixel_format = struct.pack(">BBBBHHHBBBxxx", 32, 24, 0, 1, 255, 255, 255, 16, 8, 0)
sock.sendall(struct.pack(">Bxxx", 0) + pixel_format)
sock.sendall(struct.pack(">BBH", 2, 0, 1) + struct.pack(">i", 0))
sock.sendall(struct.pack(">BBHHHH", 3, 0, 0, 0, width, height))
message_type = read_exact(sock, 1)[0]
if message_type != 0:
    raise RuntimeError(f"unexpected VNC message {message_type}")
_, rectangles = struct.unpack(">BH", read_exact(sock, 3))
image = Image.new("RGB", (width, height))
for _ in range(rectangles):
    x, y, w, h, encoding = struct.unpack(">HHHHi", read_exact(sock, 12))
    if encoding != 0:
        raise RuntimeError(f"unexpected VNC encoding {encoding}")
    raw = read_exact(sock, w * h * 4)
    tile = Image.frombytes("RGB", (w, h), raw, "raw", "BGRX")
    image.paste(tile, (x, y))
out = sys.argv[1] if len(sys.argv) > 1 else "/tmp/efidrm-bhyve/vnc.png"
image.save(out)
print(f"{name}: {width}x{height} -> {out}")
