"""Live mirror of the CYD screen on the PC, with mouse -> touch.

  python tools/mirror.py                 open the window (click / drag = touch on the device)
  python tools/mirror.py --snapshot f.png   headless: collect the stream for 3 s and save one PNG (for testing)

The window holds the serial port, so other tools (cyd.py) can't run at the same time.
"""
import struct, sys, threading, time
import numpy as np
import serial

import os
PORT, BAUD = os.environ.get("CYD_PORT", "COM4"), 921600  # set CYD_PORT to your serial port
W, H = 320, 240
SC = 3

fb = np.zeros((H, W, 3), np.uint8)
dirty = threading.Event()
ser = serial.Serial(PORT, BAUD, timeout=0.05)
ser.dtr = False
ser.rts = False
try:
    ser.set_buffer_size(rx_size=1 << 20)   # big driver buffer so the reader thread can't overflow it
except Exception:
    pass


def reader(stop):
    buf = bytearray()
    while not stop.is_set():
        data = ser.read(max(1, ser.in_waiting))
        if data:
            buf += data
        while True:
            i = buf.find(b"SN")
            if i < 0:
                del buf[:-1]
                break
            if len(buf) - i < 10:
                break
            x, y, w, h = struct.unpack("<HHHH", buf[i + 2:i + 10])
            if w == 0 or h == 0 or x + w > W or y + h > H:
                del buf[:i + 2]          # not a real header: resync
                continue
            need = i + 10 + w * h * 2
            if len(buf) < need:
                break
            px = np.frombuffer(bytes(buf[i + 10:need]), dtype="<u2").reshape(h, w).astype(np.uint16)
            r = ((px >> 11) & 31) * 255 // 31
            g = ((px >> 5) & 63) * 255 // 63
            b = (px & 31) * 255 // 31
            fb[y:y + h, x:x + w] = np.stack([r, g, b], axis=2).astype(np.uint8)
            dirty.set()
            del buf[:need]


def start():
    time.sleep(1.5)                      # the port may reset the board when it opens
    ser.reset_input_buffer()
    ser.write(b"M1\n")


if "--snapshot" in sys.argv:
    from PIL import Image
    stop = threading.Event()
    threading.Thread(target=reader, args=(stop,), daemon=True).start()
    start()
    time.sleep(3.5)
    stop.set()
    ser.write(b"M0\n")
    Image.fromarray(fb).resize((W * 2, H * 2), Image.NEAREST).save(sys.argv[sys.argv.index("--snapshot") + 1])
    print("saved; nonblack pixels:", int((fb.sum(axis=2) > 0).sum()))
    sys.exit(0)

import tkinter as tk
from PIL import Image, ImageTk

stop = threading.Event()
threading.Thread(target=reader, args=(stop,), daemon=True).start()
threading.Thread(target=start, daemon=True).start()

root = tk.Tk()
root.title("CYD mirror - click or drag to touch")
canvas = tk.Canvas(root, width=W * SC, height=H * SC, highlightthickness=0, bg="black")
canvas.pack()
photo = None
last_move = 0.0


def refresh():
    global photo
    if dirty.is_set():
        dirty.clear()
        photo = ImageTk.PhotoImage(Image.fromarray(fb).resize((W * SC, H * SC), Image.NEAREST))
        canvas.delete("all")
        canvas.create_image(0, 0, image=photo, anchor="nw")
    root.after(25, refresh)


def send_pos(cmd, e):
    x = max(0, min(W - 1, e.x // SC))
    y = max(0, min(H - 1, e.y // SC))
    ser.write(f"{cmd} {x} {y}\n".encode())


def on_down(e):
    send_pos("D", e)


def on_move(e):
    global last_move
    if time.time() - last_move > 0.03:   # throttle drags
        last_move = time.time()
        send_pos("D", e)


def on_up(e):
    send_pos("D", e)
    ser.write(b"U\n")


canvas.bind("<ButtonPress-1>", on_down)
canvas.bind("<B1-Motion>", on_move)
canvas.bind("<ButtonRelease-1>", on_up)


def on_close():
    stop.set()
    try:
        ser.write(b"M0\nU\n")
    except Exception:
        pass
    root.destroy()


root.protocol("WM_DELETE_WINDOW", on_close)
refresh()
root.mainloop()
