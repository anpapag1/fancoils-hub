"""Talk to the CYD over serial: take screenshots of what LVGL renders and inject taps.

  python tools/cyd.py shot out.png
  python tools/cyd.py reset wait 3 tap 100 120 wait 0.5 shot after.png
Commands, run in order: shot FILE | tap X Y | reset | send "CMD" (any firmware serial command, see README) | wait SECONDS.
Opening the port resets the board, so keep a whole session in ONE invocation (start with `reset wait 3`).
Needs pyserial (no Pillow: PNG is written by hand).
"""
import struct, sys, time, zlib
import serial

import os
PORT, BAUD = os.environ.get("CYD_PORT", "COM4"), 921600  # set CYD_PORT to your serial port


def write_png(path, w, h, rgb):
    raw = b"".join(b"\x00" + bytes(rgb[y * w * 3:(y + 1) * w * 3]) for y in range(h))
    def chunk(t, d):
        c = struct.pack(">I", len(d)) + t + d
        return c + struct.pack(">I", zlib.crc32(t + d) & 0xFFFFFFFF)
    png = b"\x89PNG\r\n\x1a\n" + chunk(b"IHDR", struct.pack(">IIBBBBB", w, h, 8, 2, 0, 0, 0))
    png += chunk(b"IDAT", zlib.compress(raw, 6)) + chunk(b"IEND", b"")
    open(path, "wb").write(png)


def shot(s, path, scale=3):
    s.reset_input_buffer()
    s.write(b"s\n")
    W, H = 320, 240
    fb = bytearray(W * H * 3)
    buf = b""
    deadline = time.time() + 15
    while time.time() < deadline:
        buf += s.read(65536)
        while True:
            i = buf.find(b"SN")
            if i < 0 or len(buf) < i + 10:
                break
            x, y, w, h = struct.unpack("<HHHH", buf[i + 2:i + 10])
            need = i + 10 + w * h * 2
            if len(buf) < need:
                break
            px = buf[i + 10:need]
            for r in range(h):
                for c in range(w):
                    v = px[(r * w + c) * 2] | (px[(r * w + c) * 2 + 1] << 8)
                    o = ((y + r) * W + x + c) * 3
                    fb[o] = ((v >> 11) & 31) * 255 // 31
                    fb[o + 1] = ((v >> 5) & 63) * 255 // 63
                    fb[o + 2] = (v & 31) * 255 // 31
            buf = buf[need:]
        if b"DONE" in buf and buf.find(b"SN") < 0:
            break
    if scale > 1:  # nearest-neighbour upscale so details are readable
        big = bytearray(W * scale * H * scale * 3)
        for y in range(H * scale):
            for x in range(W * scale):
                o = ((y // scale) * W + x // scale) * 3
                d = (y * W * scale + x) * 3
                big[d:d + 3] = fb[o:o + 3]
        write_png(path, W * scale, H * scale, big)
    else:
        write_png(path, W, H, fb)
    print("saved", path)


def main(argv):
    s = serial.Serial(PORT, BAUD, timeout=0.2)
    s.dtr = False; s.rts = False
    i = 0
    while i < len(argv):
        c = argv[i]
        if c == "shot":
            shot(s, argv[i + 1]); i += 2
        elif c == "tap":
            s.write(f"t {argv[i + 1]} {argv[i + 2]}\n".encode()); i += 3
            time.sleep(0.15)
        elif c == "reset":
            s.dtr = False; s.rts = True; time.sleep(0.2); s.rts = False; i += 1
            time.sleep(3.0)
        elif c == "send":
            s.write((argv[i + 1] + chr(10)).encode()); i += 2
            time.sleep(0.4)
        elif c == "wait":
            time.sleep(float(argv[i + 1])); i += 2
        else:
            raise SystemExit("unknown command " + c)


if __name__ == "__main__":
    main(sys.argv[1:])
