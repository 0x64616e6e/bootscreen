#!/usr/bin/env python3
"""Record a bhyve VNC console to a video through FFmpeg."""

import argparse
import select
import socket
import struct
import subprocess
import time


def read_exact(sock, size):
    data = bytearray()
    while len(data) < size:
        chunk = sock.recv(size - len(data))
        if not chunk:
            raise EOFError("VNC server closed the connection")
        data.extend(chunk)
    return bytes(data)


def request_update(sock, width, height, incremental):
    sock.sendall(struct.pack(">BBHHHH", 3, incremental, 0, 0, width, height))


def receive_message(sock, width, height, pixels, full_refresh):
    message_type = read_exact(sock, 1)[0]
    if message_type == 0:
        _, rectangles = struct.unpack(">BH", read_exact(sock, 3))
        for _ in range(rectangles):
            x, y, w, h, encoding = struct.unpack(">HHHHi", read_exact(sock, 12))
            if encoding != 0:
                raise RuntimeError("VNC server selected an unsupported encoding: %d" % encoding)
            if x + w > width or y + h > height:
                raise RuntimeError("VNC rectangle is outside the framebuffer")
            raw = read_exact(sock, w * h * 4)
            rgb = bytearray(w * h * 3)
            rgb[0::3] = raw[2::4]
            rgb[1::3] = raw[1::4]
            rgb[2::3] = raw[0::4]
            for row in range(h):
                dst = ((y + row) * width + x) * 3
                src = row * w * 3
                pixels[dst:dst + w * 3] = rgb[src:src + w * 3]
        request_update(sock, width, height, 0 if full_refresh else 1)
    elif message_type == 1:
        _, _, colors = struct.unpack(">BHH", read_exact(sock, 5))
        read_exact(sock, colors * 6)
    elif message_type == 2:
        pass
    elif message_type == 3:
        _, length = struct.unpack(">xxxI", read_exact(sock, 7))
        read_exact(sock, length)
    else:
        raise RuntimeError("unknown VNC server message: %d" % message_type)


def connect_vnc(host, port):
    deadline = time.monotonic() + 10
    while True:
        try:
            sock = socket.create_connection((host, port), timeout=2)
            break
        except OSError:
            if time.monotonic() >= deadline:
                raise
            time.sleep(0.1)
    sock.settimeout(10)
    sock.sendall(read_exact(sock, 12))
    count = read_exact(sock, 1)[0]
    security_types = read_exact(sock, count)
    if 1 not in security_types:
        raise RuntimeError("VNC server offers no unencrypted test access: %s" % list(security_types))
    sock.sendall(b"\x01")
    if struct.unpack(">I", read_exact(sock, 4))[0] != 0:
        raise RuntimeError("VNC security negotiation failed")
    sock.sendall(b"\x01")
    server_init = read_exact(sock, 24)
    width, height = struct.unpack(">HH", server_init[:4])
    name_length = struct.unpack(">I", server_init[20:24])[0]
    name = read_exact(sock, name_length).decode("utf-8", "replace")
    pixel_format = struct.pack(">BBBBHHHBBBxxx", 32, 24, 0, 1,
                               255, 255, 255, 16, 8, 0)
    sock.sendall(struct.pack(">Bxxx", 0) + pixel_format)
    sock.sendall(struct.pack(">BBH", 2, 0, 1) + struct.pack(">i", 0))
    print("VNC: %s %dx%d" % (name, width, height), flush=True)
    return sock, width, height


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("output")
    parser.add_argument("-H", "--host", default="127.0.0.1")
    parser.add_argument("-p", "--port", type=int, default=5900)
    parser.add_argument("-r", "--fps", type=int, default=10)
    parser.add_argument("-d", "--duration", type=float,
                        help="seconds to record; default is until Ctrl-C or VNC disconnect")
    parser.add_argument("--incremental", action="store_true",
                        help="allow dirty-rectangle updates (uses less bandwidth but may ghost)")
    args = parser.parse_args()
    if args.fps < 1 or args.fps > 60:
        parser.error("fps must be between 1 and 60")
    if args.duration is not None and args.duration <= 0:
        parser.error("duration must be positive")

    sock, width, height = connect_vnc(args.host, args.port)
    pixels = bytearray(width * height * 3)
    request_update(sock, width, height, 0)
    command = [
        "ffmpeg", "-hide_banner", "-loglevel", "warning", "-y",
        "-f", "rawvideo", "-pixel_format", "rgb24",
        "-video_size", "%dx%d" % (width, height),
        "-framerate", str(args.fps), "-i", "pipe:0", "-an",
        "-c:v", "libx264", "-preset", "veryfast", "-crf", "20",
        "-pix_fmt", "yuv420p", "-movflags", "+faststart", args.output,
    ]
    encoder = subprocess.Popen(command, stdin=subprocess.PIPE)
    frames = 0
    started = time.monotonic()
    next_frame = started
    reason = "duration reached"
    try:
        while args.duration is None or time.monotonic() - started < args.duration:
            now = time.monotonic()
            timeout = max(0, next_frame - now)
            readable, _, _ = select.select([sock], [], [], timeout)
            if readable:
                receive_message(sock, width, height, pixels, not args.incremental)
            now = time.monotonic()
            if now >= next_frame:
                encoder.stdin.write(pixels)
                frames += 1
                next_frame += 1.0 / args.fps
    except KeyboardInterrupt:
        reason = "interrupted"
    except (EOFError, ConnectionError, BrokenPipeError) as error:
        reason = str(error)
    finally:
        sock.close()
        if encoder.stdin is not None:
            encoder.stdin.close()
        result = encoder.wait()
    if result != 0:
        raise SystemExit("ffmpeg exited with status %d" % result)
    elapsed = time.monotonic() - started
    print("Recorded %d frames in %.2f seconds (%s) -> %s" %
          (frames, elapsed, reason, args.output))


if __name__ == "__main__":
    main()
