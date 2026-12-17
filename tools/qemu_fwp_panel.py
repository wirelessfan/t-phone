#!/usr/bin/env python3
"""
Host virtual FWP (Fixed-Wireless Phone) 240x320 LCD + photorealistic Matte White
desktop phone shell for QEMU u560-t4 (-global u560-fwp-panel.chardev=fwp).

Protocol:
  QEMU -> Host: "FWPF" (4B LE) + x1(H), y1(H), x2(H), y2(H), payload_len(I) + RGB565 LE pixels
  Host -> QEMU: "FWPK" (4B LE) + keycode(H), pressed(B), rsv(B)
"""

import argparse
import math
import os
import socket
import struct
import threading
import time
from PIL import Image, ImageDraw, ImageFont

FRAME_MAGIC = 0x46505746  # LE "FWPF"
KEY_MAGIC   = 0x4B505746  # LE "FWPK"
PANEL_W     = 240
PANEL_H     = 320

BASE_W      = 740
BASE_H      = 636
LCD_X       = 274
LCD_Y       = 62
LCD_W       = 216
LCD_H       = 288

KEYCODES = {
    "0": ord("0"), "1": ord("1"), "2": ord("2"), "3": ord("3"), "4": ord("4"),
    "5": ord("5"), "6": ord("6"), "7": ord("7"), "8": ord("8"), "9": ord("9"),
    "*": ord("*"), "STAR": ord("*"),
    "#": ord("#"), "HASH": ord("#"),
    "UP": 0x0001, "DOWN": 0x0002, "LEFT": 0x0003, "RIGHT": 0x0004, "OK": 0x0005,
    "LSK": 0x0006, "MENU": 0x0006,
    "RSK": 0x0007, "CLEAR": 0x0007,
    "BACK": 0x0008,
    "CALL": 0x0010, "HANGUP": 0x0011, "END": 0x0011,
    "HF": 0x0012, "HANDSFREE": 0x0012,
    "MUTE": 0x0013,
    "VOL+": 0x0014, "VOL_UP": 0x0014,
    "VOL-": 0x0015, "VOL_DN": 0x0015,
    "SOS": 0x0016,
    "M1": 0x0017, "M2": 0x0018, "M3": 0x0019,
    "WIFI_ON": 0x001A, "WIFI_OFF": 0x001B,
    "HOOK": 0x0020,
    "SIM_CALL": 0x00F0, "SIM_SMS": 0x00F1,
}


def rgb565_to_rgb888(raw: bytes) -> bytes:
    """Convert little-endian RGB565 buffer to packed RGB888 bytes via Pillow C codec."""
    n_pix = len(raw) // 2
    if n_pix <= 0:
        return b""
    return Image.frombytes("RGB", (n_pix, 1), raw[: n_pix * 2], "raw", "BGR;16").tobytes()


class FwpBridge:
    def __init__(self, host: str, port: int):
        self.host = host
        self.port = port
        self.sock = None
        self.lock = threading.Lock()
        self.fb = Image.new("RGB", (PANEL_W, PANEL_H), (0, 0, 0))
        self.frame_count = 0
        self.connected = False
        self.stop_evt = threading.Event()
        self.frame_evt = threading.Event()

    def connect(self, timeout: float = 15.0) -> bool:
        deadline = time.time() + timeout
        while not self.stop_evt.is_set() and time.time() < deadline:
            try:
                s = socket.create_connection((self.host, self.port), timeout=2.0)
                s.setsockopt(socket.IPPROTO_TCP, socket.TCP_NODELAY, 1)
                s.settimeout(None)
                with self.lock:
                    self.sock = s
                    self.connected = True
                return True
            except OSError:
                time.sleep(0.2)
        return False

    def close(self):
        self.stop_evt.set()
        with self.lock:
            self.connected = False
            if self.sock is not None:
                try:
                    self.sock.close()
                except OSError:
                    pass
                self.sock = None

    def send_key(self, keycode: int, pressed: int):
        pkt = struct.pack("<I H B B", KEY_MAGIC, keycode & 0xFFFF, pressed & 0xFF, 0)
        with self.lock:
            if self.sock is not None:
                try:
                    self.sock.sendall(pkt)
                except OSError:
                    pass

    def tap_key(self, keycode: int, hold_s: float = 0.04):
        self.send_key(keycode, 1)
        time.sleep(hold_s)
        self.send_key(keycode, 0)

    def _recv_exact(self, s: socket.socket, n: int) -> bytes:
        buf = bytearray(n)
        view = memoryview(buf)
        pos = 0
        while pos < n and not self.stop_evt.is_set():
            got = s.recv_into(view[pos:])
            if got == 0:
                raise EOFError("socket closed")
            pos += got
        return bytes(buf)

    def rx_loop(self, on_update=None):
        while not self.stop_evt.is_set():
            if not self.connected:
                if not self.connect(timeout=2.0):
                    continue
            with self.lock:
                s = self.sock
            if s is None:
                continue
            try:
                hdr = self._recv_exact(s, 16)
                magic, x1, y1, x2, y2, plen = struct.unpack("<I H H H H I", hdr)
                if magic != FRAME_MAGIC:
                    continue
                if plen > PANEL_W * PANEL_H * 2:
                    raise ValueError(f"invalid payload len {plen}")
                payload = self._recv_exact(s, plen)
                w = x2 - x1 + 1
                h = y2 - y1 + 1
                if w > 0 and h > 0 and len(payload) == w * h * 2:
                    patch = Image.frombytes("RGB", (w, h), payload, "raw", "BGR;16")
                    with self.lock:
                        self.fb.paste(patch, (x1, y1))
                        self.frame_count += 1
                    self.frame_evt.set()
                    if on_update is not None:
                        on_update()
            except (OSError, EOFError, ValueError):
                with self.lock:
                    self.connected = False
                    if self.sock is not None:
                        try:
                            self.sock.close()
                        except OSError:
                            pass
                        self.sock = None
                time.sleep(0.25)


# ---------------------------------------------------------------------------
# Product-accurate Matte White FWP Shell Renderer (2x supersampled Pillow)
# ---------------------------------------------------------------------------

def _load_font(size: int, bold: bool = False):
    candidates = [
        r"C:\Windows\Fonts\msyhbd.ttc" if bold else r"C:\Windows\Fonts\msyh.ttc",
        r"C:\Windows\Fonts\segoeuib.ttf" if bold else r"C:\Windows\Fonts\segoeui.ttf",
        r"C:\Windows\Fonts\arialbd.ttf" if bold else r"C:\Windows\Fonts\arial.ttf",
    ]
    for p in candidates:
        if os.path.exists(p):
            try:
                return ImageFont.truetype(p, size)
            except Exception:
                pass
    return ImageFont.load_default()


class WhitePhoneRenderer:
    """Renders the matte pearl-white FWP chassis + clickable key zones."""

    def __init__(self, scale: float = 1.0):
        self.scale = scale
        self.w = int(round(BASE_W * scale))
        self.h = int(round(BASE_H * scale))
        self.ss = 2
        self.buttons = []  # list of dicts: {id, key, rect(x1,y1,x2,y2), kind}
        self._build_layout()

    def _build_layout(self):
        b = self.buttons
        b.clear()
        # Handset hook switch
        b.append({"id": "HOOK", "key": "HOOK", "rect": (132, 48, 232, 560), "kind": "handset"})
        # Red SOS Heart button
        b.append({"id": "SOS", "key": "SOS", "rect": (540, 88, 608, 156), "kind": "sos"})
        # Right column photo speed dials M1..M3, MUTE, Blue HF
        b.append({"id": "M1", "key": "M1", "rect": (544, 180, 604, 240), "kind": "photo",
                  "shirt": "#2563EB", "hair": "#1E293B", "skin": "#F3C6A5", "tag": "M1"})
        b.append({"id": "M2", "key": "M2", "rect": (544, 250, 604, 310), "kind": "photo",
                  "shirt": "#0F172A", "hair": "#334155", "skin": "#F6D0B5", "tag": "M2"})
        b.append({"id": "M3", "key": "M3", "rect": (544, 320, 604, 380), "kind": "photo",
                  "shirt": "#64748B", "hair": "#94A3B8", "skin": "#F1C3A1", "tag": "M3"})
        b.append({"id": "MUTE", "key": "MUTE", "rect": (544, 396, 604, 424), "kind": "pill", "label": "静音"})
        b.append({"id": "HF", "key": "HF", "rect": (542, 444, 606, 508), "kind": "hf"})

        # Nav & Call Cluster (y=362..418)
        b.append({"id": "LSK", "key": "LSK", "rect": (254, 362, 318, 386), "kind": "dots"})
        b.append({"id": "CALL", "key": "CALL", "rect": (254, 392, 318, 418), "kind": "call"})
        b.append({"id": "UP", "key": "UP", "rect": (362, 362, 404, 380), "kind": "tri_up"})
        b.append({"id": "DOWN", "key": "DOWN", "rect": (362, 400, 404, 418), "kind": "tri_down"})
        b.append({"id": "LEFT", "key": "LEFT", "rect": (328, 372, 360, 408), "kind": "tri_left"})
        b.append({"id": "RIGHT", "key": "RIGHT", "rect": (406, 372, 438, 408), "kind": "tri_right"})
        b.append({"id": "OK", "key": "OK", "rect": (362, 382, 404, 398), "kind": "ok", "label": "确认"})
        b.append({"id": "RSK", "key": "RSK", "rect": (448, 362, 512, 386), "kind": "back_arrow"})
        b.append({"id": "HANGUP", "key": "HANGUP", "rect": (448, 392, 512, 418), "kind": "hangup"})

        # 3x4 Big-Font Digit Keypad (x=254..512, y=424..552)
        rows = [
            [("1", "1", "一"), ("2", "2", "ABC"), ("3", "3", "DEF")],
            [("4", "4", "GHI"), ("5", "5", "JKL"), ("6", "6", "MNO")],
            [("7", "7", "PQRS"), ("8", "8", "TUV"), ("9", "9", "WXYZ")],
            [("*", "*", "+"), ("0", "0", "SPACE"), ("#", "#", "")],
        ]
        kx0, ky0, kw, kh, gx, gy = 254, 424, 82, 29, 6, 4
        for r, row in enumerate(rows):
            for c, (kname, big, sub) in enumerate(row):
                x1 = kx0 + c * (kw + gx)
                y1 = ky0 + r * (kh + gy)
                b.append({
                    "id": kname, "key": kname,
                    "rect": (x1, y1, x1 + kw, y1 + kh),
                    "kind": "digit", "big": big, "sub": sub
                })

        # Bottom utility row: WIFI开 / WIFI关 / 音量- / 音量+ (y=560..584)
        utils = [
            ("WIFI_ON", "WIFI 开"), ("WIFI_OFF", "WIFI 关"),
            ("VOL-", "音量 -"), ("VOL+", "音量 +")
        ]
        ux0, uw, ug = 254, 61, 5
        for idx, (kn, lbl) in enumerate(utils):
            x1 = ux0 + idx * (uw + ug)
            b.append({
                "id": kn, "key": kn,
                "rect": (x1, 560, x1 + uw, 584),
                "kind": "util", "label": lbl
            })

        # Simulator footer pills (below white phone body)
        b.append({"id": "SIM_CALL", "key": "SIM_CALL", "rect": (548, 602, 626, 628), "kind": "sim", "label": "模拟来电", "bg": "#D97706"})
        b.append({"id": "SIM_SMS", "key": "SIM_SMS", "rect": (636, 602, 714, 628), "kind": "sim", "label": "模拟短信", "bg": "#0D9488"})

    def _rrect(self, draw: ImageDraw.ImageDraw, rect, radius, fill, outline=None, width=1):
        s = self.ss
        x1, y1, x2, y2 = [int(v * s) for v in rect]
        draw.rounded_rectangle((x1, y1, x2, y2), radius=int(radius * s),
                               fill=fill, outline=outline, width=int(width * s))

    def _draw_phone_icon(self, draw, cx, cy, col, up_arch: bool):
        s = self.ss
        px, py = int(cx * s), int(cy * s)
        r_arc = int(11 * s)
        if up_arch:
            # Classic green handset arch
            pts = [
                (px - 10 * s, py + 3 * s), (px - 6 * s, py - 2 * s),
                (px, py - 3 * s), (px + 6 * s, py - 2 * s), (px + 10 * s, py + 3 * s)
            ]
            draw.line(pts, fill=col, width=int(3.2 * s), joint="curve")
            draw.rounded_rectangle((px - 12 * s, py, px - 6 * s, py + 5 * s), radius=int(2 * s), fill=col)
            draw.rounded_rectangle((px + 6 * s, py, px + 12 * s, py + 5 * s), radius=int(2 * s), fill=col)
        else:
            # Hangup red handset arch (drooping ends)
            pts = [
                (px - 10 * s, py + 2 * s), (px - 6 * s, py - 2 * s),
                (px, py - 3 * s), (px + 6 * s, py - 2 * s), (px + 10 * s, py + 2 * s)
            ]
            draw.line(pts, fill=col, width=int(3.2 * s), joint="curve")
            draw.rounded_rectangle((px - 12 * s, py + 1 * s, px - 6 * s, py + 6 * s), radius=int(2 * s), fill=col)
            draw.rounded_rectangle((px + 6 * s, py + 1 * s, px + 12 * s, py + 6 * s), radius=int(2 * s), fill=col)

    def _draw_heart_outline(self, draw, cx, cy, scale_px, col):
        s = self.ss
        pts = []
        for i in range(60):
            t = (2.0 * math.pi * i) / 60.0
            hx = 16 * (math.sin(t) ** 3)
            hy = -(13 * math.cos(t) - 5 * math.cos(2 * t) - 2 * math.cos(3 * t) - math.cos(4 * t))
            pts.append((cx * s + hx * (scale_px * s / 17.0), cy * s + hy * (scale_px * s / 17.0)))
        pts.append(pts[0])
        draw.line(pts, fill=col, width=int(2.2 * s), joint="curve")

    def _draw_speaker_icon(self, draw, cx, cy, col):
        s = self.ss
        px, py = cx * s, cy * s
        poly = [
            (px - 10 * s, py - 4 * s), (px - 5 * s, py - 4 * s),
            (px + 2 * s, py - 10 * s), (px + 2 * s, py + 10 * s),
            (px - 5 * s, py + 4 * s), (px - 10 * s, py + 4 * s)
        ]
        draw.polygon(poly, outline=col, width=int(2 * s))
        draw.arc((px + 1 * s, py - 6 * s, px + 9 * s, py + 6 * s), -60, 60, fill=col, width=int(2 * s))
        draw.arc((px + 2 * s, py - 10 * s, px + 14 * s, py + 10 * s), -55, 55, fill=col, width=int(2 * s))

    def _draw_avatar(self, draw, btn):
        s = self.ss
        x1, y1, x2, y2 = btn["rect"]
        cx, cy = (x1 + x2) * 0.5, (y1 + y2) * 0.5
        # Soft photo frame background
        self._rrect(draw, (x1 + 3, y1 + 3, x2 - 3, y2 - 3), 5, fill="#E6ECF3")
        # Shoulders sitting flush on bottom inner edge
        self._rrect(draw, (cx - 17, cy + 7, cx + 17, y2 - 3), 8, fill=btn["shirt"])
        # Neck + Head + Hair
        draw.rectangle(((cx - 3) * s, (cy + 2) * s, (cx + 3) * s, (cy + 10) * s), fill=btn["skin"])
        draw.ellipse(((cx - 10) * s, (y1 + 9) * s, (cx + 10) * s, (y1 + 27) * s), fill=btn["hair"])
        draw.ellipse(((cx - 8) * s, (y1 + 13) * s, (cx + 8) * s, (y1 + 31) * s), fill=btn["skin"])
        f_tag = _load_font(8 * s, bold=True)
        draw.text(((x1 + 6) * s, (y1 + 5) * s), btn["tag"], fill="#475569", font=f_tag)

    def _draw_button(self, draw, btn, pressed: bool, offhook: bool):
        s = self.ss
        kind = btn["kind"]
        rect = btn["rect"]
        x1, y1, x2, y2 = rect
        dy = 1.5 if pressed else 0.0

        if kind == "handset":
            # Cradle recess
            self._rrect(draw, (132, 48, 232, 560), 22, fill="#DCE3EC", outline="#CBD5E1", width=1.2)
            self._rrect(draw, (136, 52, 228, 556), 20, fill="#E6ECF3")
            # Sculpted white handset (shifts subtly when off-hook)
            ox = -7 if offhook else 0
            oy = -10 if offhook else 0
            hx1, hy1, hx2, hy2 = 138 + ox, 54 + oy, 226 + ox, 554 + oy
            # Drop shadow
            self._rrect(draw, (hx1 + (8 if offhook else 3), hy1 + (10 if offhook else 4),
                               hx2 + (8 if offhook else 3), hy2 + (10 if offhook else 4)),
                        28, fill="#B6C2D0")
            # Outer white shell
            self._rrect(draw, (hx1, hy1, hx2, hy2), 28, fill="#FFFFFF", outline="#CBD5E1", width=1.5)
            # Inner contoured grip waist (slight 3D shading)
            self._rrect(draw, (hx1 + 4, hy1 + 4, hx2 - 4, hy2 - 4), 24, fill="#F3F6FA")
            # Earpiece & mouth cups subtle highlight
            self._rrect(draw, (hx1 + 6, hy1 + 8, hx2 - 6, hy1 + 104), 20, fill="#FAFCFF")
            self._rrect(draw, (hx1 + 6, hy2 - 104, hx2 - 6, hy2 - 8), 20, fill="#FAFCFF")
            # Earpiece speaker slot
            self._rrect(draw, (hx1 + 28, hy1 + 46, hx2 - 28, hy1 + 52), 3, fill="#CBD5E1")
            # Hook status badge
            badge_col = "#16A34A" if offhook else "#94A3B8"
            badge_txt = "摘机" if offhook else "挂机"
            self._rrect(draw, (hx1 + 22, hy1 + 244, hx2 - 22, hy1 + 266), 8, fill=badge_col)
            f = _load_font(10 * s, bold=True)
            draw.text(((hx1 + hx2) * 0.5 * s, (hy1 + 255) * s), badge_txt, fill="#FFFFFF", font=f, anchor="mm")
            return

        if kind == "sos":
            cx, cy = (x1 + x2) * 0.5, (y1 + y2) * 0.5
            if not pressed:
                draw.ellipse(((x1 + 2) * s, (y1 + 4) * s, (x2 + 2) * s, (y2 + 4) * s), fill="#CBD5E1")
            draw.ellipse((x1 * s, (y1 + dy) * s, x2 * s, (y2 + dy) * s),
                         fill="#B91C1C" if pressed else "#DC2626", outline="#991B1B", width=int(1.5 * s))
            draw.ellipse(((x1 + 8) * s, (y1 + 8 + dy) * s, (x2 - 8) * s, (y2 - 8 + dy) * s),
                         outline="#FCA5A5", width=int(1.2 * s))
            self._draw_heart_outline(draw, cx, cy + 1 + dy, 13, "#FFFFFF")
            return

        if kind == "hf":
            cx, cy = (x1 + x2) * 0.5, (y1 + y2) * 0.5
            if not pressed:
                draw.ellipse(((x1 + 2) * s, (y1 + 4) * s, (x2 + 2) * s, (y2 + 4) * s), fill="#CBD5E1")
            draw.ellipse((x1 * s, (y1 + dy) * s, x2 * s, (y2 + dy) * s),
                         fill="#1D4ED8" if pressed else "#2563EB", outline="#1E40AF", width=int(1.5 * s))
            self._draw_speaker_icon(draw, cx, cy + dy, "#FFFFFF")
            return

        if kind == "photo":
            if not pressed:
                self._rrect(draw, (x1 + 1, y1 + 3, x2 + 1, y2 + 3), 8, fill="#CBD5E1")
            self._rrect(draw, (x1, y1 + dy, x2, y2 + dy), 8,
                        fill="#E2E8F0" if pressed else "#FFFFFF", outline="#CBD5E1", width=1.4)
            self._draw_avatar(draw, btn)
            return

        if kind == "sim":
            bg = btn["bg"]
            self._rrect(draw, (x1, y1 + dy, x2, y2 + dy), 7, fill=bg)
            f = _load_font(11 * s, bold=True)
            draw.text(((x1 + x2) * 0.5 * s, (y1 + y2) * 0.5 * s + dy * s),
                      btn["label"], fill="#FFFFFF", font=f, anchor="mm")
            return

        # White/light pearl keys on white chassis (clear tactile bezel + drop shadow)
        if not pressed:
            self._rrect(draw, (x1 + 1, y1 + 2.5, x2 + 1, y2 + 2.5), 7, fill="#CBD5E1")
        bg = "#E2E8F0" if pressed else ("#F1F5F9" if kind == "ok" else "#FFFFFF")
        self._rrect(draw, (x1, y1 + dy, x2, y2 + dy), 7, fill=bg, outline="#C4CFD9", width=1.2)

        cx, cy = (x1 + x2) * 0.5, (y1 + y2) * 0.5 + dy
        if kind == "digit":
            f_big = _load_font(16 * s, bold=True)
            f_sub = _load_font(9 * s, bold=False)
            draw.text(((x1 + 22) * s, cy * s), btn["big"], fill="#0F172A", font=f_big, anchor="mm")
            if btn["sub"] == "SPACE":
                sx, sy = (x2 - 22) * s, (cy + 2) * s
                draw.line([(sx - 7 * s, sy - 3 * s), (sx - 7 * s, sy + 2 * s),
                           (sx + 7 * s, sy + 2 * s), (sx + 7 * s, sy - 3 * s)],
                          fill="#64748B", width=int(1.6 * s))
            elif btn["sub"]:
                draw.text(((x2 - 22) * s, (cy + 1) * s), btn["sub"], fill="#64748B", font=f_sub, anchor="mm")
        elif kind == "call":
            self._draw_phone_icon(draw, cx, cy, "#16A34A", up_arch=True)
        elif kind == "hangup":
            self._draw_phone_icon(draw, cx, cy, "#DC2626", up_arch=False)
        elif kind == "dots":
            for dx in (-8, 0, 8):
                draw.ellipse(((cx + dx - 1.8) * s, (cy - 1.8) * s,
                              (cx + dx + 1.8) * s, (cy + 1.8) * s), fill="#1E293B")
        elif kind == "back_arrow":
            px, py = cx * s, cy * s
            draw.line([(px - 7 * s, py + 2 * s), (px + 5 * s, py + 2 * s),
                       (px + 8 * s, py - 1 * s), (px + 5 * s, py - 4 * s),
                       (px - 6 * s, py - 4 * s)], fill="#1E293B", width=int(1.8 * s))
            draw.polygon([(px - 9 * s, py - 4 * s), (px - 4 * s, py - 7 * s),
                          (px - 4 * s, py - 1 * s)], fill="#1E293B")
        elif kind in ("tri_up", "tri_down", "tri_left", "tri_right"):
            px, py = cx * s, cy * s
            if kind == "tri_up":
                pts = [(px, py - 4 * s), (px - 5 * s, py + 3 * s), (px + 5 * s, py + 3 * s)]
            elif kind == "tri_down":
                pts = [(px, py + 4 * s), (px - 5 * s, py - 3 * s), (px + 5 * s, py - 3 * s)]
            elif kind == "tri_left":
                pts = [(px - 4 * s, py), (px + 3 * s, py - 5 * s), (px + 3 * s, py + 5 * s)]
            else:
                pts = [(px + 4 * s, py), (px - 3 * s, py - 5 * s), (px - 3 * s, py + 5 * s)]
            draw.polygon(pts, fill="#1E293B")
        else:
            sz = 10 if kind in ("util", "ok") else 11
            f = _load_font(sz * s, bold=(kind == "ok"))
            draw.text((cx * s, cy * s), btn["label"], fill="#1E293B", font=f, anchor="mm")

    def render_chassis(self, pressed_id: str = None, offhook: bool = False) -> Image.Image:
        s = self.ss
        img = Image.new("RGB", (BASE_W * s, BASE_H * s), "#E5EBF1")
        draw = ImageDraw.Draw(img)

        # 1. Coiled white handset cord (cleanly routed out left edge above footer bar)
        for loop_i in range(9):
            lx = 160 - loop_i * 15
            ly = 562 - loop_i * 4
            draw.ellipse((lx * s, ly * s, (lx + 16) * s, (ly + 26) * s),
                         outline="#CBD5E1", width=int(5 * s))
            draw.ellipse((lx * s, ly * s, (lx + 16) * s, (ly + 26) * s),
                         outline="#FFFFFF", width=int(3 * s))

        # 2. Angled White 5G Antenna on upper-right edge with seamless rounded tip
        draw.line([(628 * s, 212 * s), (694 * s, 24 * s)], fill="#CBD5E1", width=int(20 * s))
        draw.ellipse((684 * s, 14 * s, 704 * s, 34 * s), fill="#CBD5E1")
        draw.line([(628 * s, 212 * s), (694 * s, 24 * s)], fill="#F8FAFC", width=int(16 * s))
        draw.ellipse((686 * s, 16 * s, 702 * s, 32 * s), fill="#F8FAFC")
        self._rrect(draw, (614, 198, 636, 230), 6, fill="#E2E8F0", outline="#CBD5E1", width=1.2)

        # 3. Main Matte Pearl-White Phone Chassis + Soft Shadow
        self._rrect(draw, (118, 52, 638, 600), 28, fill="#CBD5E1")
        self._rrect(draw, (112, 46, 632, 594), 28, fill="#E2E8F0", outline="#CBD5E1", width=1.5)
        self._rrect(draw, (113, 47, 629, 590), 27, fill="#F8FAFC")

        # 4. Top-Center Dark Glossy Glass LCD Bezel (contains 216x288 LCD hole)
        self._rrect(draw, (252, 54, 512, 356), 14, fill="#CBD5E1")
        self._rrect(draw, (253, 55, 511, 355), 13, fill="#0F141C", outline="#334155", width=1.2)
        self._rrect(draw, (LCD_X - 2, LCD_Y - 2, LCD_X + LCD_W + 2, LCD_Y + LCD_H + 2),
                    4, fill="#000000", outline="#1E293B", width=1)

        # 5. All sculpted buttons & handset
        for btn in self.buttons:
            if btn["kind"] == "sim":
                continue
            self._draw_button(draw, btn, pressed=(btn["id"] == pressed_id), offhook=offhook)

        # 6. Bottom dev simulator footer pills (rendered directly on desk bar)
        for btn in self.buttons:
            if btn["kind"] == "sim":
                self._draw_button(draw, btn, pressed=(btn["id"] == pressed_id), offhook=offhook)

        out = img.resize((self.w, self.h), Image.Resampling.LANCZOS)
        return out

    def hit_test(self, px: int, py: int):
        bx = px / self.scale
        by = py / self.scale
        for btn in self.buttons:
            x1, y1, x2, y2 = btn["rect"]
            if x1 <= bx <= x2 and y1 <= by <= y2:
                return btn
        return None


def compose_preview(lcd_img_path: str, out_path: str, scale: float = 1.0):
    renderer = WhitePhoneRenderer(scale=scale)
    chassis = renderer.render_chassis(pressed_id=None, offhook=False)
    if lcd_img_path and os.path.exists(lcd_img_path):
        lcd = Image.open(lcd_img_path).convert("RGB")
        lw = int(round(LCD_W * scale))
        lh = int(round(LCD_H * scale))
        lcd_rs = lcd.resize((lw, lh), Image.Resampling.LANCZOS)
        chassis.paste(lcd_rs, (int(round(LCD_X * scale)), int(round(LCD_Y * scale))))
    draw = ImageDraw.Draw(chassis)
    f = _load_font(max(10, int(11 * scale)), bold=False)
    draw.text((int(120 * scale), int(615 * scale)), "CONNECTED  |  Frames: preview  |  5G FWP White Edition",
              fill="#334155", font=f, anchor="lm")
    chassis.save(out_path)
    print(f"[ok] saved white phone shell preview: {out_path}")
    return 0


def run_headless(args):
    bridge = FwpBridge(args.host, args.port)
    t = threading.Thread(target=bridge.rx_loop, daemon=True)
    t.start()

    deadline = time.time() + args.timeout
    got_boot = False
    while time.time() < deadline:
        with bridge.lock:
            if bridge.frame_count > 0 and bridge.fb.getbbox() is not None:
                got_boot = True
                break
        time.sleep(0.05)

    if not got_boot:
        print("[err] timed out waiting for non-empty boot frame")
        bridge.close()
        return 2

    last_fc = -1
    quiet_since = time.time()
    while time.time() < deadline:
        with bridge.lock:
            fc = bridge.frame_count
        if fc != last_fc:
            last_fc = fc
            quiet_since = time.time()
        elif fc >= 4 and (time.time() - quiet_since) >= 1.2:
            break
        time.sleep(0.05)

    boot_path = f"{args.headless_capture}_boot.png"
    with bridge.lock:
        bridge.fb.copy().save(boot_path)
        fc_boot = bridge.frame_count
    print(f"[ok] saved boot frame ({fc_boot} updates): {boot_path}")

    if args.keys:
        tokens = [tok.strip().upper() for tok in args.keys.split(",") if tok.strip()]
        for tok in tokens:
            code = KEYCODES.get(tok)
            if code is None:
                code = int(tok, 0)
            bridge.tap_key(code, hold_s=0.06)
            time.sleep(0.15)

        wait_end = time.time() + 6.0
        last_fc = fc_boot
        quiet_since = time.time()
        got_redraw = False
        while time.time() < wait_end:
            with bridge.lock:
                fc = bridge.frame_count
            if fc > last_fc:
                last_fc = fc
                quiet_since = time.time()
                got_redraw = True
            elif got_redraw and (time.time() - quiet_since) >= 1.2:
                break
            time.sleep(0.05)

    after_path = f"{args.headless_capture}_after.png"
    with bridge.lock:
        bridge.fb.copy().save(after_path)
        fc_after = bridge.frame_count
    print(f"[ok] saved after frame ({fc_after} updates): {after_path}")
    bridge.close()
    return 0


def run_gui(args):
    import tkinter as tk
    from PIL import ImageTk

    bridge = FwpBridge(args.host, args.port)
    renderer = WhitePhoneRenderer(scale=args.scale)

    root = tk.Tk()
    root.title("U560 5G 无线固话终端 (Matte White Edition)")
    root.configure(bg="#E5EBF1")
    root.resizable(False, False)

    canvas = tk.Canvas(root, width=renderer.w, height=renderer.h,
                       highlightthickness=0, bd=0, bg="#E5EBF1")
    canvas.pack()

    bg_photo_onhook = ImageTk.PhotoImage(renderer.render_chassis(pressed_id=None, offhook=False))
    bg_photo_offhook = ImageTk.PhotoImage(renderer.render_chassis(pressed_id=None, offhook=True))

    state = {
        "offhook": False,
        "lcd_photo": None,
        "lcd_dirty": True,
        "last_status": None,
    }

    lcd_x = int(round(LCD_X * args.scale))
    lcd_y = int(round(LCD_Y * args.scale))
    lcd_w = int(round(LCD_W * args.scale))
    lcd_h = int(round(LCD_H * args.scale))

    bg_item = canvas.create_image(0, 0, anchor="nw", image=bg_photo_onhook)
    lcd_item = canvas.create_image(lcd_x, lcd_y, anchor="nw")
    press_rect = canvas.create_rectangle(
        0, 0, 1, 1, fill="#38BDF8", stipple="gray25", outline="#0284C7", width=2, state="hidden"
    )
    press_oval = canvas.create_oval(
        0, 0, 1, 1, fill="#38BDF8", stipple="gray25", outline="#0284C7", width=2, state="hidden"
    )
    status_item = canvas.create_text(
        int(114 * args.scale), int(615 * args.scale),
        anchor="w", fill="#334155",
        font=("Microsoft YaHei", max(9, int(10 * args.scale))),
        text=f"等待连接 {args.host}:{args.port} ..."
    )

    btn_by_key = {b["key"]: b for b in renderer.buttons}

    def show_press_overlay(btn):
        if btn is None or btn["kind"] == "handset":
            return
        x1, y1, x2, y2 = [v * args.scale for v in btn["rect"]]
        if btn["kind"] in ("sos", "hf"):
            canvas.coords(press_oval, x1, y1, x2, y2)
            canvas.itemconfigure(press_oval, state="normal")
            canvas.itemconfigure(press_rect, state="hidden")
        else:
            canvas.coords(press_rect, x1, y1, x2, y2)
            canvas.itemconfigure(press_rect, state="normal")
            canvas.itemconfigure(press_oval, state="hidden")

    def hide_press_overlay():
        canvas.itemconfigure(press_rect, state="hidden")
        canvas.itemconfigure(press_oval, state="hidden")

    def mark_lcd_dirty():
        state["lcd_dirty"] = True

    def refresh_tk():
        img = None
        with bridge.lock:
            conn = bridge.connected
            fc = bridge.frame_count
            if state["lcd_dirty"]:
                img = bridge.fb.resize((lcd_w, lcd_h), Image.Resampling.BILINEAR)
                state["lcd_dirty"] = False

        if img is not None:
            state["lcd_photo"] = ImageTk.PhotoImage(img)
            canvas.itemconfigure(lcd_item, image=state["lcd_photo"])

        st_key = (conn, fc, state["offhook"])
        if st_key != state["last_status"]:
            state["last_status"] = st_key
            hook_s = "摘机" if state["offhook"] else "挂机"
            dot = "●" if conn else "○"
            canvas.itemconfigure(
                status_item,
                text=f"{dot} {'已连接' if conn else '未连接'}   |   刷新帧: {fc}   |   手柄: {hook_s}",
                fill="#0F766E" if conn else "#B91C1C"
            )
        root.after(16, refresh_tk)

    active_btn = [None]

    def on_mouse_down(ev):
        btn = renderer.hit_test(ev.x, ev.y)
        if btn is None:
            return
        active_btn[0] = btn
        if btn["id"] == "HOOK":
            state["offhook"] = not state["offhook"]
            canvas.itemconfigure(bg_item, image=bg_photo_offhook if state["offhook"] else bg_photo_onhook)
        else:
            show_press_overlay(btn)
        bridge.send_key(KEYCODES[btn["key"]], 1)

    def on_mouse_up(ev):
        btn = active_btn[0]
        if btn is not None:
            bridge.send_key(KEYCODES[btn["key"]], 0)
            active_btn[0] = None
        hide_press_overlay()

    canvas.bind("<ButtonPress-1>", on_mouse_down)
    canvas.bind("<ButtonRelease-1>", on_mouse_up)

    key_map = {
        "0": "0", "1": "1", "2": "2", "3": "3", "4": "4",
        "5": "5", "6": "6", "7": "7", "8": "8", "9": "9",
        "asterisk": "*", "numbersign": "#",
        "Up": "UP", "Down": "DOWN", "Left": "LEFT", "Right": "RIGHT",
        "Return": "OK", "BackSpace": "BACK", "Escape": "HANGUP",
    }

    def on_key_press(ev):
        kn = key_map.get(ev.keysym)
        if kn is None and ev.char in ("*", "#"):
            kn = ev.char
        if kn is not None:
            code = KEYCODES[kn]
            show_press_overlay(btn_by_key.get(kn))
            bridge.send_key(code, 1)
            root.after(30, lambda c=code: (bridge.send_key(c, 0), hide_press_overlay()))

    root.bind("<KeyPress>", on_key_press)

    t = threading.Thread(target=bridge.rx_loop, args=(mark_lcd_dirty,), daemon=True)
    t.start()
    root.after(16, refresh_tk)

    def on_close():
        bridge.close()
        root.destroy()

    root.protocol("WM_DELETE_WINDOW", on_close)
    root.mainloop()
    return 0


def main():
    ap = argparse.ArgumentParser(description="QEMU U560 T-Phone Matte White Virtual Panel")
    ap.add_argument("--host", default="127.0.0.1")
    ap.add_argument("--port", type=int, default=5560)
    ap.add_argument("--scale", type=float, default=1.0)
    ap.add_argument("--headless-capture", default="",
                    help="Save <prefix>_boot.png and <prefix>_after.png without GUI")
    ap.add_argument("--keys", default="",
                    help="Comma-separated keys to inject in headless mode")
    ap.add_argument("--timeout", type=float, default=15.0)
    ap.add_argument("--preview-shell", default="",
                    help="Render the white desktop phone shell to PNG and exit")
    ap.add_argument("--lcd-img", default="",
                    help="Optional 240x320 PNG to embed inside the shell preview")
    args = ap.parse_args()

    if args.preview_shell:
        raise SystemExit(compose_preview(args.lcd_img, args.preview_shell, args.scale))
    if args.headless_capture:
        raise SystemExit(run_headless(args))
    raise SystemExit(run_gui(args))


if __name__ == "__main__":
    main()
